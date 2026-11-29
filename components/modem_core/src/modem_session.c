#define _POSIX_C_SOURCE 200809L

#include "modem_session.h"
#include "modem_dsp.h"

#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netdb.h>
#include <netinet/in.h>
#include <arpa/inet.h>

static void set_nonblocking(int fd)
{
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) {
        (void)fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    }
}

static void emit_audio_cmd(modem_session_t *sess,
                           audio_cmd_type_t type,
                           bool answer_mode,
                           const char *digits)
{
    if (!sess || !sess->hal.audio_cmd) {
        return;
    }
    audio_cmd_t cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.type         = type;
    cmd.modulation   = modem_at_get_modulation(&sess->at);
    cmd.answer_mode  = answer_mode;
    cmd.eu_profile   = sess->at.active.eu_call_progress;
    cmd.volume       = sess->at.active.speaker_volume;
    cmd.speaker_mode = sess->at.active.speaker_mode;
    cmd.dtmf_ms      = sess->at.active.sregs[SREG_DTMF_DURATION_MS];
    if (digits) {
        memcpy(cmd.digits, digits, sizeof(cmd.digits) - 1);
        cmd.digits[sizeof(cmd.digits) - 1] = '\0';
    }
    sess->hal.audio_cmd(sess->hal_ctx, &cmd);
}

static void serial_tx_bytes(modem_session_t *sess,
                            const uint8_t *data,
                            size_t len,
                            uint64_t now_us)
{
    if (!sess || !data || len == 0) {
        return;
    }
    if (sess->hal.serial_tx) {
        sess->hal.serial_tx(sess->hal_ctx, data, len);
    }
    sess->rd_led_off_us = now_us + ((uint64_t)MODEM_LED_PULSE_MS * 1000ULL);
}

static void close_active_call(modem_session_t *sess)
{
    if (sess->tcp_sock >= 0) {
        close(sess->tcp_sock);
        sess->tcp_sock = -1;
    }
    if (sess->pending_accept_sock >= 0) {
        close(sess->pending_accept_sock);
        sess->pending_accept_sock = -1;
    }
    sess->carrier_detect = false;
    sess->off_hook = false;
    sess->ring_indicator = false;
    sess->call_stage = CALL_STAGE_IDLE;
    sess->at.state = MODEM_STATE_COMMAND;
    sess->at.active.sregs[SREG_RING_COUNTER] = 0;
    emit_audio_cmd(sess, AUDIO_CMD_STOP, false, NULL);
}

static int open_tcp_connection(const char *host, uint16_t port, modem_result_t *fail_reason)
{
    char port_str[8];
    snprintf(port_str, sizeof(port_str), "%u", (unsigned)port);

    struct addrinfo hints;
    struct addrinfo *res = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family   = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    if (getaddrinfo(host, port_str, &hints, &res) != 0 || !res) {
        *fail_reason = MODEM_RES_NO_ANSWER;
        return -1;
    }

    int sock = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (sock < 0) {
        freeaddrinfo(res);
        *fail_reason = MODEM_RES_NO_CARRIER;
        return -1;
    }

    struct timeval tv = { .tv_sec = 5, .tv_usec = 0 };
    (void)setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    if (connect(sock, res->ai_addr, res->ai_addrlen) != 0) {
        *fail_reason = (errno == ECONNREFUSED) ? MODEM_RES_BUSY : MODEM_RES_NO_ANSWER;
        close(sock);
        freeaddrinfo(res);
        return -1;
    }

    freeaddrinfo(res);
    set_nonblocking(sock);
    return sock;
}

/* --- AT Engine Callbacks --- */

static void sess_cb_emit_tx(void *ctx, const char *data, size_t len)
{
    modem_session_t *sess = (modem_session_t *)ctx;
    if (sess->hal.serial_tx && data && len > 0) {
        sess->hal.serial_tx(sess->hal_ctx, (const uint8_t *)data, len);
    }
}

static bool sess_cb_on_dial(void *ctx,
                            const char *host,
                            uint16_t port,
                            bool pulse_dial,
                            bool raw_override)
{
    modem_session_t *sess = (modem_session_t *)ctx;
    close_active_call(sess);

    strncpy(sess->dial_host, host, sizeof(sess->dial_host) - 1);
    sess->dial_host[sizeof(sess->dial_host) - 1] = '\0';
    sess->dial_port = port;
    sess->dial_pulse = pulse_dial;
    sess->dial_raw_override = raw_override;
    sess->answer_handshake = false;

    sess->off_hook = true;
    sess->at.state = MODEM_STATE_DIALING;
    sess->call_stage = CALL_STAGE_DIALING_DIGITS;

    char digits[32];
    modem_dsp_dial_str_to_digits(host, digits, sizeof(digits));
    emit_audio_cmd(sess,
                   pulse_dial ? AUDIO_CMD_DIAL_PULSE : AUDIO_CMD_DIAL_DTMF,
                   false,
                   digits);
    return true;
}

static bool sess_cb_on_answer(void *ctx)
{
    modem_session_t *sess = (modem_session_t *)ctx;
    if (sess->pending_accept_sock < 0) {
        return false;
    }
    sess->tcp_sock = sess->pending_accept_sock;
    sess->pending_accept_sock = -1;
    set_nonblocking(sess->tcp_sock);

    sess->ring_indicator = false;
    sess->off_hook = true;
    sess->answer_handshake = true;
    sess->dial_raw_override = false;
    sess->at.state = MODEM_STATE_HANDSHAKING;
    sess->call_stage = CALL_STAGE_HANDSHAKING;
    emit_audio_cmd(sess, AUDIO_CMD_HANDSHAKE, true, NULL);
    return true;
}

static void sess_cb_on_hangup(void *ctx, bool off_hook)
{
    modem_session_t *sess = (modem_session_t *)ctx;
    close_active_call(sess);
    sess->off_hook = off_hook;
    if (off_hook) {
        emit_audio_cmd(sess, AUDIO_CMD_DIAL_TONE, false, NULL);
    }
}

static bool sess_cb_on_return_online(void *ctx)
{
    modem_session_t *sess = (modem_session_t *)ctx;
    modem_escape_init(&sess->escape, sess->pacer.last_update_us);
    return true;
}

static bool sess_cb_save_profile(void *ctx, uint8_t idx, const modem_profile_t *prof)
{
    modem_session_t *sess = (modem_session_t *)ctx;
    if (sess->hal.save_profile) {
        return sess->hal.save_profile(sess->hal_ctx, idx, prof);
    }
    return true;
}

static bool sess_cb_load_profile(void *ctx, uint8_t idx, modem_profile_t *prof_out)
{
    modem_session_t *sess = (modem_session_t *)ctx;
    if (sess->hal.load_profile) {
        return sess->hal.load_profile(sess->hal_ctx, idx, prof_out);
    }
    return false;
}

static bool sess_cb_save_phonebook(void *ctx, uint8_t slot, const char *entry)
{
    modem_session_t *sess = (modem_session_t *)ctx;
    if (sess->hal.save_phonebook) {
        return sess->hal.save_phonebook(sess->hal_ctx, slot, entry);
    }
    return true;
}

static bool sess_cb_wifi_connect(void *ctx, const char *ssid, const char *pass)
{
    modem_session_t *sess = (modem_session_t *)ctx;
    if (sess->hal.wifi_connect) {
        return sess->hal.wifi_connect(sess->hal_ctx, ssid, pass);
    }
    return true;
}

static void sess_cb_wifi_status(void *ctx, char *buf, size_t buf_max)
{
    modem_session_t *sess = (modem_session_t *)ctx;
    if (sess->hal.wifi_status) {
        sess->hal.wifi_status(sess->hal_ctx, buf, buf_max);
    } else {
        snprintf(buf, buf_max, "WIFI: %s | SSID: \"%s\" | IP: %s",
                 sess->wifi_connected ? "CONNECTED" : "DISCONNECTED",
                 sess->at.wifi_ssid[0] ? sess->at.wifi_ssid : "<none>",
                 sess->wifi_ip_str[0] ? sess->wifi_ip_str : "0.0.0.0");
    }
}

static void sess_cb_set_dte_baud(void *ctx, uint32_t new_baud)
{
    modem_session_t *sess = (modem_session_t *)ctx;
    if (sess->hal.set_dte_baud) {
        sess->hal.set_dte_baud(sess->hal_ctx, new_baud);
    }
}

static bool sess_cb_read_dip_switches(void *ctx, uint8_t *sw_mask_out)
{
    modem_session_t *sess = (modem_session_t *)ctx;
    if (sess->hal.read_dip_switches) {
        return sess->hal.read_dip_switches(sess->hal_ctx, sw_mask_out);
    }
    return false;
}

/* --- Public Session API --- */

void modem_session_init(modem_session_t *sess, const modem_session_hal_t *hal, void *hal_ctx)
{
    if (!sess) {
        return;
    }
    memset(sess, 0, sizeof(*sess));
    sess->tcp_sock = -1;
    sess->listen_sock = -1;
    sess->pending_accept_sock = -1;
    sess->ring_cadence_us = 3000000ULL; /* 3.0s default ring cadence */
    if (hal) {
        sess->hal = *hal;
    }
    sess->hal_ctx = hal_ctx;

    modem_at_callbacks_t cbs = {
        .emit_tx              = sess_cb_emit_tx,
        .on_dial              = sess_cb_on_dial,
        .on_answer            = sess_cb_on_answer,
        .on_hangup            = sess_cb_on_hangup,
        .on_return_online     = sess_cb_on_return_online,
        .on_save_profile      = sess_cb_save_profile,
        .on_load_profile      = sess_cb_load_profile,
        .on_save_phonebook    = sess_cb_save_phonebook,
        .on_wifi_connect      = sess_cb_wifi_connect,
        .on_wifi_status       = sess_cb_wifi_status,
        .on_set_dte_baud      = sess_cb_set_dte_baud,
        .on_read_dip_switches = sess_cb_read_dip_switches
    };
    modem_at_init(&sess->at, &cbs, sess);
}

void modem_session_shutdown(modem_session_t *sess)
{
    if (!sess) {
        return;
    }
    close_active_call(sess);
    if (sess->listen_sock >= 0) {
        close(sess->listen_sock);
        sess->listen_sock = -1;
        sess->bound_listen_port = 0;
    }
}

int modem_session_bind_listener(modem_session_t *sess, uint16_t port, uint16_t *actual_port_out)
{
    if (!sess) {
        return -1;
    }
    if (sess->listen_sock >= 0) {
        close(sess->listen_sock);
        sess->listen_sock = -1;
        sess->bound_listen_port = 0;
    }

    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) {
        return -1;
    }

    int opt = 1;
    (void)setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port        = htons(port);

    if (bind(s, (struct sockaddr *)&addr, sizeof(addr)) != 0 || listen(s, 2) != 0) {
        close(s);
        return -1;
    }

    set_nonblocking(s);

    struct sockaddr_in bound_addr;
    socklen_t bound_len = sizeof(bound_addr);
    uint16_t bound_port = port;
    if (getsockname(s, (struct sockaddr *)&bound_addr, &bound_len) == 0) {
        bound_port = ntohs(bound_addr.sin_port);
    }

    sess->listen_sock = s;
    sess->bound_listen_port = bound_port;
    if (actual_port_out) {
        *actual_port_out = bound_port;
    }
    return 0;
}

static void refresh_hw_lines(modem_session_t *sess,
                             uint64_t now_us,
                             bool dtr_active,
                             bool rts_active)
{
    bool cts = true;
    bool dcd = (sess->at.active.dcd_mode == 0) ? true : sess->carrier_detect;
    bool dsr = (sess->at.active.dsr_mode == 0) ? true : sess->carrier_detect;
    bool ri  = sess->ring_indicator;

    uint8_t leds = 0;
    if (sess->wifi_connected) {
        leds |= MODEM_LED_BIT_WIFI;
    }
    if (sess->at.active.sregs[SREG_AUTO_ANSWER_RINGS] > 0 || ri) {
        leds |= MODEM_LED_BIT_AA;
    }
    if (sess->off_hook) {
        leds |= MODEM_LED_BIT_OH;
    }
    if (now_us < sess->sd_led_off_us) {
        leds |= MODEM_LED_BIT_SD;
    }
    if (now_us < sess->rd_led_off_us) {
        leds |= MODEM_LED_BIT_RD;
    }
    if (dtr_active) {
        leds |= MODEM_LED_BIT_TR;
    }
    if (cts) {
        leds |= MODEM_LED_BIT_CS;
    }
    if (sess->carrier_detect) {
        leds |= MODEM_LED_BIT_CD;
    }

    sess->hw_lines.dtr_in   = dtr_active;
    sess->hw_lines.rts_in   = rts_active;
    sess->hw_lines.cts_out  = cts;
    sess->hw_lines.dcd_out  = dcd;
    sess->hw_lines.dsr_out  = dsr;
    sess->hw_lines.ri_out   = ri;
    sess->hw_lines.led_mask = leds;
}

bool modem_session_apply_autobaud_pulse(modem_session_t *sess, uint32_t low_pulse_us)
{
    if (!sess ||
        !sess->at.active.auto_baud ||
        sess->at.state != MODEM_STATE_COMMAND ||
        sess->at.cmd_len != 0) {
        return false;
    }
    uint32_t detected = modem_autobaud_detect_from_pulse_us(low_pulse_us);
    if (detected == 0 || detected == sess->at.active.dte_baud) {
        return false;
    }
    sess->at.active.dte_baud = detected;
    if (sess->hal.set_dte_baud) {
        sess->hal.set_dte_baud(sess->hal_ctx, detected);
    }
    return true;
}

void modem_session_receive_serial(modem_session_t *sess,
                                  const uint8_t *data,
                                  size_t len,
                                  uint64_t now_us)
{
    if (!sess || !data || len == 0) {
        return;
    }

    sess->sd_led_off_us = now_us + ((uint64_t)MODEM_LED_PULSE_MS * 1000ULL);

    /* Any keypress during dialing or handshaking aborts the outbound call attempt */
    if (sess->at.state == MODEM_STATE_DIALING || sess->at.state == MODEM_STATE_HANDSHAKING) {
        close_active_call(sess);
        modem_at_emit_result(&sess->at, MODEM_RES_NO_CARRIER, 0);
        return;
    }

    if (sess->at.state == MODEM_STATE_COMMAND ||
        sess->at.state == MODEM_STATE_RINGING ||
        sess->at.state == MODEM_STATE_ONLINE_COMMAND) {
        for (size_t i = 0; i < len; i++) {
            modem_at_feed_char(&sess->at, data[i]);
        }
        return;
    }

    if (sess->at.state == MODEM_STATE_ONLINE && sess->tcp_sock >= 0) {
        uint8_t s2  = sess->at.active.sregs[SREG_ESCAPE_CHAR];
        uint8_t s12 = sess->at.active.sregs[SREG_ESCAPE_GUARD_20MS];
        bool fsk_live = (sess->at.active.speaker_mode == 2 &&
                         modem_at_get_target_bps(&sess->at) == 300);

        for (size_t i = 0; i < len; i++) {
            uint8_t fwd[4];
            size_t fwd_len = modem_escape_feed_byte(&sess->escape, data[i], now_us, s2, s12, fwd);
            if (fwd_len > 0) {
                if (fsk_live && sess->hal.fsk_push_byte) {
                    for (size_t k = 0; k < fwd_len; k++) {
                        sess->hal.fsk_push_byte(sess->hal_ctx, false, fwd[k]);
                    }
                }
                uint8_t formatted[8];
                size_t net_len = modem_telnet_format_serial_tx(&sess->telnet,
                                                               fwd, fwd_len,
                                                               formatted, sizeof(formatted));
                if (net_len > 0) {
                    (void)send(sess->tcp_sock, formatted, net_len, 0);
                }
            }
        }
    }
}

void modem_session_step(modem_session_t *sess,
                        uint64_t now_us,
                        bool dtr_active,
                        bool rts_active,
                        bool audio_seq_done)
{
    if (!sess) {
        return;
    }

    /* 1. Monitor DTR drop transitions (AT&D1 / AT&D2 / AT&D3) */
    if (sess->prev_dtr_active && !dtr_active) {
        if (sess->at.state == MODEM_STATE_ONLINE) {
            if (sess->at.active.dtr_mode == 1) {
                sess->at.state = MODEM_STATE_ONLINE_COMMAND;
                modem_at_emit_result(&sess->at, MODEM_RES_OK, 0);
            } else if (sess->at.active.dtr_mode == 2) {
                close_active_call(sess);
                modem_at_emit_result(&sess->at, MODEM_RES_NO_CARRIER, 0);
            } else if (sess->at.active.dtr_mode == 3) {
                close_active_call(sess);
                (void)modem_at_execute_line(&sess->at, "ATZ0");
            }
        }
    }

    /* 1b. Microsoft / Hayes Legacy Serial PnP COM Handshake (DTR+RTS rise at 1200 baud) */
    if (sess->at.state == MODEM_STATE_COMMAND &&
        sess->at.active.pnp_enabled &&
        sess->at.active.dte_baud == 1200 &&
        dtr_active && rts_active &&
        (!sess->prev_dtr_active || !sess->prev_rts_active)) {
        char pnp_pkt[96];
        size_t pnp_len = modem_format_legacy_pnp_id(pnp_pkt, sizeof(pnp_pkt));
        serial_tx_bytes(sess, (const uint8_t *)pnp_pkt, pnp_len, now_us);
    }

    sess->prev_dtr_active = dtr_active;
    sess->prev_rts_active = rts_active;

    /* 2. Check incoming TCP listener socket when idle in COMMAND or RINGING state */
    if (sess->listen_sock >= 0 &&
        sess->tcp_sock < 0 &&
        sess->pending_accept_sock < 0 &&
        sess->at.state == MODEM_STATE_COMMAND) {
        struct sockaddr_in cli_addr;
        socklen_t cli_len = sizeof(cli_addr);
        int accepted = accept(sess->listen_sock, (struct sockaddr *)&cli_addr, &cli_len);
        if (accepted >= 0) {
            set_nonblocking(accepted);
            sess->pending_accept_sock = accepted;
            sess->at.state = MODEM_STATE_RINGING;
            sess->at.active.sregs[SREG_RING_COUNTER] = 0;
            sess->last_ring_time_us = 0;
        }
    }

    if (sess->at.state == MODEM_STATE_RINGING && sess->pending_accept_sock >= 0) {
        uint64_t elapsed_ring = (sess->last_ring_time_us == 0)
                              ? sess->ring_cadence_us
                              : (now_us - sess->last_ring_time_us);
        if (elapsed_ring >= sess->ring_cadence_us) {
            sess->last_ring_time_us = now_us;
            sess->ring_indicator = true;
            sess->at.active.sregs[SREG_RING_COUNTER]++;
            modem_at_emit_result(&sess->at, MODEM_RES_RING, 0);

            uint8_t s0 = sess->at.active.sregs[SREG_AUTO_ANSWER_RINGS];
            if (s0 > 0 && sess->at.active.sregs[SREG_RING_COUNTER] >= s0) {
                (void)sess_cb_on_answer(sess);
                audio_seq_done = false;
            }
        } else if (elapsed_ring >= (sess->ring_cadence_us / 3)) {
            sess->ring_indicator = false;
        }
    }

    /* 3. Progress Call Stage State Machine */
    switch (sess->call_stage) {
    case CALL_STAGE_DIALING_DIGITS:
        if (audio_seq_done) {
            sess->call_stage = CALL_STAGE_RINGBACK_CONNECTING;
            emit_audio_cmd(sess, AUDIO_CMD_RINGBACK, false, NULL);
            sess->tcp_sock = open_tcp_connection(sess->dial_host,
                                                 sess->dial_port,
                                                 &sess->pending_fail_result);
        }
        break;

    case CALL_STAGE_RINGBACK_CONNECTING:
        if (audio_seq_done) {
            if (sess->tcp_sock >= 0) {
                sess->call_stage = CALL_STAGE_HANDSHAKING;
                sess->at.state = MODEM_STATE_HANDSHAKING;
                emit_audio_cmd(sess, AUDIO_CMD_HANDSHAKE, sess->answer_handshake, NULL);
            } else {
                sess->call_stage = CALL_STAGE_FAIL_TONE;
                emit_audio_cmd(sess,
                               (sess->pending_fail_result == MODEM_RES_BUSY)
                                   ? AUDIO_CMD_BUSY : AUDIO_CMD_REORDER,
                               false,
                               NULL);
            }
        }
        break;

    case CALL_STAGE_HANDSHAKING:
        if (audio_seq_done) {
            uint32_t bps = modem_at_get_target_bps(&sess->at);
            bool use_telnet = sess->dial_raw_override ? false : sess->at.active.telnet_mode;
            modem_telnet_init(&sess->telnet, use_telnet);
            modem_pacer_init(&sess->pacer, bps, now_us);
            modem_escape_init(&sess->escape, now_us);

            sess->carrier_detect = true;
            sess->call_stage = CALL_STAGE_ONLINE;
            sess->at.state = MODEM_STATE_ONLINE;

            if (sess->at.active.speaker_mode == 2 && bps == 300) {
                emit_audio_cmd(sess, AUDIO_CMD_CARRIER_DATA_FSK, sess->answer_handshake, NULL);
            } else {
                emit_audio_cmd(sess, AUDIO_CMD_STOP, false, NULL);
            }
            modem_at_emit_result(&sess->at, MODEM_RES_CONNECT, bps);
        }
        break;

    case CALL_STAGE_FAIL_TONE:
        if (audio_seq_done) {
            modem_result_t r = sess->pending_fail_result;
            close_active_call(sess);
            modem_at_emit_result(&sess->at, r, 0);
        }
        break;

    default:
        break;
    }

    /* 4. Check TIES +++ Post-Guard Timer & Token-Bucket Paced Network RX when ONLINE */
    if (sess->at.state == MODEM_STATE_ONLINE && sess->tcp_sock >= 0) {
        uint8_t s2  = sess->at.active.sregs[SREG_ESCAPE_CHAR];
        uint8_t s12 = sess->at.active.sregs[SREG_ESCAPE_GUARD_20MS];
        uint8_t flush_buf[3];
        size_t flush_len = 0;

        if (modem_escape_check_timer(&sess->escape, now_us, s2, s12, flush_buf, &flush_len)) {
            sess->at.state = MODEM_STATE_ONLINE_COMMAND;
            modem_at_emit_result(&sess->at, MODEM_RES_OK, 0);
        } else if (flush_len > 0) {
            uint8_t formatted[6];
            size_t net_len = modem_telnet_format_serial_tx(&sess->telnet,
                                                           flush_buf, flush_len,
                                                           formatted, sizeof(formatted));
            (void)send(sess->tcp_sock, formatted, net_len, 0);
        }

        /* Respect hardware RTS flow control (when AT&K3 is active, stall RX if host deasserted RTS) */
        bool host_ready = (sess->at.active.flow_control != MODEM_FLOW_RTSCTS) || rts_active;
        if (host_ready) {
            uint8_t net_buf[256];
            uint8_t serial_out[256];
            uint8_t net_reply[64];

            size_t quota = modem_pacer_available_bytes(&sess->pacer, now_us);
            if (quota > sizeof(net_buf)) {
                quota = sizeof(net_buf);
            }
            if (quota > 0) {
                ssize_t r = recv(sess->tcp_sock, net_buf, quota, 0);
                if (r > 0) {
                    modem_pacer_consume_bytes(&sess->pacer, (size_t)r);
                    size_t s_len = 0, rep_len = 0;
                    modem_telnet_process_net_rx(&sess->telnet,
                                                net_buf, (size_t)r,
                                                serial_out, sizeof(serial_out), &s_len,
                                                net_reply, sizeof(net_reply), &rep_len);
                    if (rep_len > 0) {
                        (void)send(sess->tcp_sock, net_reply, rep_len, 0);
                    }
                    if (s_len > 0) {
                        if (sess->at.active.speaker_mode == 2 &&
                            modem_at_get_target_bps(&sess->at) == 300 &&
                            sess->hal.fsk_push_byte) {
                            for (size_t k = 0; k < s_len; k++) {
                                sess->hal.fsk_push_byte(sess->hal_ctx, true, serial_out[k]);
                            }
                        }
                        serial_tx_bytes(sess, serial_out, s_len, now_us);
                    }
                } else if (r == 0 || (r < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
                    close_active_call(sess);
                    modem_at_emit_result(&sess->at, MODEM_RES_NO_CARRIER, 0);
                }
            }
        }
    }

    /* 5. Update DCE RS-232 output pin states and front-panel LED bitmask */
    refresh_hw_lines(sess, now_us, dtr_active, rts_active);
}
