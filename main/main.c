/*
 * ESP32-S3 Retro Modem — Dual-Core ESP-IDF Firmware Entry Point
 *
 * Core 0: DCE Serial Mux (8-wire RS-232 UART + USB-CDC), Hayes AT Command Engine,
 *         TIES +++ Guard-Time Detector, RFC 854 Telnet IAC Filter, Token-Bucket
 *         Baud Rate Pacer, LwIP Non-Blocking TCP Client/Server, Front-Panel LEDs.
 * Core 1: 24 kHz 16-bit I2S DMA Real-Time ITU-T / Bell DSP Audio Synthesizer.
 */

#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <netdb.h>
#include <arpa/inet.h>
#include <unistd.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "driver/uart.h"
#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "nvs.h"

#include "modem_pins.h"
#include "modem_types.h"
#include "modem_dsp.h"
#include "modem_at.h"
#include "modem_escape.h"
#include "modem_telnet.h"
#include "modem_pacer.h"

static const char *TAG = "retromodem";

#define RS232_UART_NUM          UART_NUM_1
#define I2S_DMA_BLOCK_SAMPLES   256

typedef enum {
    CALL_STAGE_IDLE = 0,
    CALL_STAGE_DIALING_DIGITS,
    CALL_STAGE_RINGBACK_CONNECTING,
    CALL_STAGE_HANDSHAKING,
    CALL_STAGE_ONLINE,
    CALL_STAGE_FAIL_TONE
} call_stage_t;

typedef struct {
    modem_at_t          at;
    modem_escape_t      escape;
    modem_telnet_t      telnet;
    modem_pacer_t       pacer;

    QueueHandle_t       audio_cmd_q;
    volatile bool       audio_seq_done;

    int                 tcp_sock;
    int                 listen_sock;
    uint16_t            bound_listen_port;
    int                 pending_accept_sock;
    uint64_t            last_ring_time_us;

    call_stage_t        call_stage;
    char                dial_host[96];
    uint16_t            dial_port;
    bool                dial_pulse;
    bool                dial_raw_override;
    modem_result_t      pending_fail_result;

    bool                off_hook;
    bool                carrier_detect;
    bool                ring_indicator;
    bool                wifi_connected;
    char                wifi_ip_str[32];

    uint64_t            sd_led_off_us;
    uint64_t            rd_led_off_us;
    bool                prev_dtr_active;
} retro_modem_app_t;

static retro_modem_app_t g_app;

/* --- Hardware RS-232 & Front-Panel GPIO Driver --- */

static void hw_gpio_init(void)
{
    /* Outputs: DCE control lines + 8 Front-Panel LEDs */
    const uint64_t out_mask =
        (1ULL << MODEM_PIN_RS232_CTS_OUT) |
        (1ULL << MODEM_PIN_RS232_DSR_OUT) |
        (1ULL << MODEM_PIN_RS232_DCD_OUT) |
        (1ULL << MODEM_PIN_RS232_RI_OUT)  |
        (1ULL << MODEM_PIN_LED_WIFI)      |
        (1ULL << MODEM_PIN_LED_AA)        |
        (1ULL << MODEM_PIN_LED_OH)        |
        (1ULL << MODEM_PIN_LED_SD)        |
        (1ULL << MODEM_PIN_LED_RD)        |
        (1ULL << MODEM_PIN_LED_TR)        |
        (1ULL << MODEM_PIN_LED_CS)        |
        (1ULL << MODEM_PIN_LED_CD);

    gpio_config_t out_cfg = {
        .pin_bit_mask = out_mask,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };
    gpio_config(&out_cfg);

    /* Inputs: Host DTR and RTS (active-low on TTL side of MAX3243/MAX3232 inverter) */
    const uint64_t in_mask =
        (1ULL << MODEM_PIN_RS232_DTR_IN) |
        (1ULL << MODEM_PIN_RS232_RTS_IN);

    gpio_config_t in_cfg = {
        .pin_bit_mask = in_mask,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };
    gpio_config(&in_cfg);
}

static bool hw_get_dtr_active(void)
{
    /* MAX3243/MAX3232 inverts RS-232 logic: +V (asserted) -> TTL LOW (0) */
    return gpio_get_level(MODEM_PIN_RS232_DTR_IN) == 0;
}

static bool hw_get_rts_active(void)
{
    return gpio_get_level(MODEM_PIN_RS232_RTS_IN) == 0;
}

static void hw_refresh_dce_and_leds(retro_modem_app_t *app, uint64_t now_us)
{
    bool dtr = hw_get_dtr_active();
    bool cts = true; /* Ready to accept DTE bytes */
    bool dcd = (app->at.active.dcd_mode == 0) ? true : app->carrier_detect;
    bool dsr = (app->at.active.dsr_mode == 0) ? true : app->carrier_detect;
    bool ri  = app->ring_indicator;

    /* Drive MAX3243 / MAX3232 TTL inputs (active LOW -> RS-232 +V asserted) */
    gpio_set_level(MODEM_PIN_RS232_CTS_OUT, cts ? 0 : 1);
    gpio_set_level(MODEM_PIN_RS232_DCD_OUT, dcd ? 0 : 1);
    gpio_set_level(MODEM_PIN_RS232_DSR_OUT, dsr ? 0 : 1);
    gpio_set_level(MODEM_PIN_RS232_RI_OUT,  ri  ? 0 : 1);

    /* Drive Front-Panel LEDs (active HIGH) */
    bool aa_led = (app->at.active.sregs[SREG_AUTO_ANSWER_RINGS] > 0) || ri;
    bool sd_led = (now_us < app->sd_led_off_us);
    bool rd_led = (now_us < app->rd_led_off_us);

    gpio_set_level(MODEM_PIN_LED_WIFI, app->wifi_connected ? 1 : 0);
    gpio_set_level(MODEM_PIN_LED_AA,   aa_led ? 1 : 0);
    gpio_set_level(MODEM_PIN_LED_OH,   app->off_hook ? 1 : 0);
    gpio_set_level(MODEM_PIN_LED_SD,   sd_led ? 1 : 0);
    gpio_set_level(MODEM_PIN_LED_RD,   rd_led ? 1 : 0);
    gpio_set_level(MODEM_PIN_LED_TR,   dtr ? 1 : 0);
    gpio_set_level(MODEM_PIN_LED_CS,   cts ? 1 : 0);
    gpio_set_level(MODEM_PIN_LED_CD,   app->carrier_detect ? 1 : 0);
}

static void hw_uart_init(uint32_t baud_rate)
{
    uart_config_t uart_cfg = {
        .baud_rate = (int)baud_rate,
        .data_bits = UART_DATA_8_BITS,
        .parity    = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT
    };
    uart_driver_install(RS232_UART_NUM, 4096, 4096, 0, NULL, 0);
    uart_param_config(RS232_UART_NUM, &uart_cfg);
    uart_set_pin(RS232_UART_NUM,
                 MODEM_PIN_RS232_RXD_OUT, /* Modem TX -> Host RXD (DB9 Pin 2) */
                 MODEM_PIN_RS232_TXD_IN,  /* Modem RX <- Host TXD (DB9 Pin 3) */
                 UART_PIN_NO_CHANGE,
                 UART_PIN_NO_CHANGE);
}

/* --- Audio Command Helper (Core 0 -> Core 1) --- */

static void send_audio_cmd(retro_modem_app_t *app, audio_cmd_type_t type, const char *digits)
{
    audio_cmd_t cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.type         = type;
    cmd.modulation   = modem_at_get_modulation(&app->at);
    cmd.answer_mode  = false;
    cmd.eu_profile   = app->at.active.eu_call_progress;
    cmd.volume       = app->at.active.speaker_volume;
    cmd.speaker_mode = app->at.active.speaker_mode;
    cmd.dtmf_ms      = app->at.active.sregs[SREG_DTMF_DURATION_MS];
    if (digits) {
        strncpy(cmd.digits, digits, sizeof(cmd.digits) - 1);
    }
    app->audio_seq_done = false;
    xQueueSend(app->audio_cmd_q, &cmd, 0);
}

/* --- Serial Output Helper --- */

static void serial_write_bytes(retro_modem_app_t *app, const uint8_t *data, size_t len)
{
    if (!data || len == 0) {
        return;
    }
    /* Respect hardware RTS flow control when AT&K3 is active */
    if (app->at.active.flow_control == MODEM_FLOW_RTSCTS && !hw_get_rts_active()) {
        /* Host deasserted RTS: wait briefly up to 20ms */
        vTaskDelay(pdMS_TO_TICKS(5));
    }
    uart_write_bytes(RS232_UART_NUM, (const char *)data, len);
    app->rd_led_off_us = (uint64_t)esp_timer_get_time() + (MODEM_LED_PULSE_MS * 1000ULL);
}

/* --- AT Engine Platform Callbacks --- */

static void cb_emit_tx(void *ctx, const char *data, size_t len)
{
    retro_modem_app_t *app = (retro_modem_app_t *)ctx;
    serial_write_bytes(app, (const uint8_t *)data, len);
}

static void close_active_call(retro_modem_app_t *app)
{
    if (app->tcp_sock >= 0) {
        close(app->tcp_sock);
        app->tcp_sock = -1;
    }
    app->carrier_detect = false;
    app->off_hook = false;
    app->ring_indicator = false;
    app->call_stage = CALL_STAGE_IDLE;
    app->at.state = MODEM_STATE_COMMAND;
    send_audio_cmd(app, AUDIO_CMD_STOP, NULL);
}

static bool cb_on_dial(void *ctx, const char *host, uint16_t port, bool pulse_dial, bool raw_override)
{
    retro_modem_app_t *app = (retro_modem_app_t *)ctx;
    close_active_call(app);

    strncpy(app->dial_host, host, sizeof(app->dial_host) - 1);
    app->dial_host[sizeof(app->dial_host) - 1] = '\0';
    app->dial_port = port;
    app->dial_pulse = pulse_dial;
    app->dial_raw_override = raw_override;

    app->off_hook = true;
    app->at.state = MODEM_STATE_DIALING;
    app->call_stage = CALL_STAGE_DIALING_DIGITS;

    char digits[32];
    modem_dsp_dial_str_to_digits(host, digits, sizeof(digits));
    send_audio_cmd(app, pulse_dial ? AUDIO_CMD_DIAL_PULSE : AUDIO_CMD_DIAL_DTMF, digits);
    return true;
}

static bool cb_on_answer(void *ctx)
{
    retro_modem_app_t *app = (retro_modem_app_t *)ctx;
    if (app->pending_accept_sock < 0) {
        return false;
    }
    app->tcp_sock = app->pending_accept_sock;
    app->pending_accept_sock = -1;
    app->ring_indicator = false;
    app->off_hook = true;
    app->at.state = MODEM_STATE_HANDSHAKING;
    app->call_stage = CALL_STAGE_HANDSHAKING;
    send_audio_cmd(app, AUDIO_CMD_HANDSHAKE, NULL);
    return true;
}

static void cb_on_hangup(void *ctx, bool off_hook)
{
    retro_modem_app_t *app = (retro_modem_app_t *)ctx;
    close_active_call(app);
    app->off_hook = off_hook;
    if (off_hook) {
        send_audio_cmd(app, AUDIO_CMD_DIAL_TONE, NULL);
    }
}

static bool cb_on_return_online(void *ctx)
{
    retro_modem_app_t *app = (retro_modem_app_t *)ctx;
    modem_escape_init(&app->escape, (uint64_t)esp_timer_get_time());
    return true;
}

static bool cb_on_save_profile(void *ctx, uint8_t idx, const modem_profile_t *prof)
{
    (void)ctx;
    nvs_handle_t h;
    if (nvs_open("modem", NVS_READWRITE, &h) != ESP_OK) {
        return false;
    }
    char key[16];
    snprintf(key, sizeof(key), "prof_%u", (unsigned)idx);
    esp_err_t err = nvs_set_blob(h, key, prof, sizeof(*prof));
    if (err == ESP_OK) {
        nvs_commit(h);
    }
    nvs_close(h);
    return (err == ESP_OK);
}

static bool cb_on_load_profile(void *ctx, uint8_t idx, modem_profile_t *prof_out)
{
    (void)ctx;
    nvs_handle_t h;
    if (nvs_open("modem", NVS_READONLY, &h) != ESP_OK) {
        return false;
    }
    char key[16];
    snprintf(key, sizeof(key), "prof_%u", (unsigned)idx);
    size_t len = sizeof(*prof_out);
    esp_err_t err = nvs_get_blob(h, key, prof_out, &len);
    nvs_close(h);
    return (err == ESP_OK && len == sizeof(*prof_out));
}

static bool cb_on_save_phonebook(void *ctx, uint8_t slot, const char *entry)
{
    (void)ctx;
    nvs_handle_t h;
    if (nvs_open("modem", NVS_READWRITE, &h) != ESP_OK) {
        return false;
    }
    char key[16];
    snprintf(key, sizeof(key), "pb_%u", (unsigned)slot);
    esp_err_t err = nvs_set_str(h, key, entry);
    if (err == ESP_OK) {
        nvs_commit(h);
    }
    nvs_close(h);
    return (err == ESP_OK);
}

static bool cb_on_wifi_connect(void *ctx, const char *ssid, const char *password)
{
    (void)ctx;
    wifi_config_t wifi_cfg;
    memset(&wifi_cfg, 0, sizeof(wifi_cfg));
    strncpy((char *)wifi_cfg.sta.ssid, ssid, sizeof(wifi_cfg.sta.ssid) - 1);
    strncpy((char *)wifi_cfg.sta.password, password, sizeof(wifi_cfg.sta.password) - 1);

    esp_wifi_disconnect();
    esp_wifi_set_config(WIFI_IF_STA, &wifi_cfg);
    esp_wifi_connect();
    return true;
}

static void cb_on_wifi_status(void *ctx, char *status_buf, size_t buf_max)
{
    retro_modem_app_t *app = (retro_modem_app_t *)ctx;
    snprintf(status_buf, buf_max, "WIFI: %s | SSID: \"%s\" | IP: %s",
             app->wifi_connected ? "CONNECTED" : "DISCONNECTED",
             app->at.wifi_ssid[0] ? app->at.wifi_ssid : "<none>",
             app->wifi_ip_str[0] ? app->wifi_ip_str : "0.0.0.0");
}

/* --- Core 1: Real-Time 24 kHz I2S DSP Task --- */

static void dsp_audio_task(void *arg)
{
    retro_modem_app_t *app = (retro_modem_app_t *)arg;
    static modem_dsp_t dsp;
    static int16_t pcm_buf[I2S_DMA_BLOCK_SAMPLES];

    modem_dsp_init(&dsp);

    /* Configure ESP32-S3 Standard I2S TX Channel for MAX98357A */
    i2s_chan_handle_t tx_chan = NULL;
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan_cfg.dma_desc_num = 6;
    chan_cfg.dma_frame_num = I2S_DMA_BLOCK_SAMPLES;
    ESP_ERROR_CHECK(i2s_new_channel(&chan_cfg, &tx_chan, NULL));

    i2s_std_config_t std_cfg = {
        .clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG(MODEM_DSP_SAMPLE_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = MODEM_PIN_I2S_BCLK,
            .ws   = MODEM_PIN_I2S_WS,
            .dout = MODEM_PIN_I2S_DOUT,
            .din  = I2S_GPIO_UNUSED,
            .invert_flags = { .mclk_inv = false, .bclk_inv = false, .ws_inv = false }
        }
    };
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(tx_chan, &std_cfg));
    ESP_ERROR_CHECK(i2s_channel_enable(tx_chan));

    ESP_LOGI(TAG, "Core 1: 24 kHz ITU-T DSP Synthesizer started");

    while (1) {
        audio_cmd_t cmd;
        while (xQueueReceive(app->audio_cmd_q, &cmd, 0) == pdTRUE) {
            modem_dsp_apply_command(&dsp, &cmd);
        }

        modem_dsp_render(&dsp, pcm_buf, I2S_DMA_BLOCK_SAMPLES);
        app->audio_seq_done = modem_dsp_is_sequence_done(&dsp);

        size_t bytes_written = 0;
        i2s_channel_write(tx_chan, pcm_buf, sizeof(pcm_buf), &bytes_written, portMAX_DELAY);
    }
}

/* --- Core 0: Protocol, AT Engine, Socket Lifecycle & Serial Bridge Task --- */

static int open_tcp_connection(const char *host, uint16_t port, modem_result_t *fail_reason)
{
    char port_str[8];
    snprintf(port_str, sizeof(port_str), "%u", (unsigned)port);

    struct addrinfo hints;
    struct addrinfo *res = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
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

    struct timeval tv = { .tv_sec = 10, .tv_usec = 0 };
    setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    if (connect(sock, res->ai_addr, res->ai_addrlen) != 0) {
        *fail_reason = (errno == ECONNREFUSED) ? MODEM_RES_BUSY : MODEM_RES_NO_ANSWER;
        close(sock);
        freeaddrinfo(res);
        return -1;
    }

    freeaddrinfo(res);
    int flags = fcntl(sock, F_GETFL, 0);
    fcntl(sock, F_SETFL, flags | O_NONBLOCK);
    return sock;
}

static void protocol_io_task(void *arg)
{
    retro_modem_app_t *app = (retro_modem_app_t *)arg;
    uint8_t rx_buf[256];
    uint8_t net_buf[512];
    uint8_t serial_out[512];
    uint8_t net_reply[64];

    ESP_LOGI(TAG, "Core 0: DCE Protocol & Serial Task started");

    while (1) {
        uint64_t now_us = (uint64_t)esp_timer_get_time();

        /* 1. Monitor DTR drop transitions (AT&D1 / AT&D2 / AT&D3) */
        bool dtr_now = hw_get_dtr_active();
        if (app->prev_dtr_active && !dtr_now) {
            if (app->at.state == MODEM_STATE_ONLINE) {
                if (app->at.active.dtr_mode == 1) {
                    app->at.state = MODEM_STATE_ONLINE_COMMAND;
                    modem_at_emit_result(&app->at, MODEM_RES_OK, 0);
                } else if (app->at.active.dtr_mode == 2) {
                    close_active_call(app);
                    modem_at_emit_result(&app->at, MODEM_RES_NO_CARRIER, 0);
                } else if (app->at.active.dtr_mode == 3) {
                    close_active_call(app);
                    modem_at_execute_line(&app->at, "ATZ0");
                }
            }
        }
        app->prev_dtr_active = dtr_now;

        /* 2. Progress Call Stage State Machine */
        switch (app->call_stage) {
        case CALL_STAGE_DIALING_DIGITS:
            if (app->audio_seq_done) {
                app->call_stage = CALL_STAGE_RINGBACK_CONNECTING;
                send_audio_cmd(app, AUDIO_CMD_RINGBACK, NULL);
                app->tcp_sock = open_tcp_connection(app->dial_host, app->dial_port, &app->pending_fail_result);
            }
            break;

        case CALL_STAGE_RINGBACK_CONNECTING:
            if (app->audio_seq_done) {
                if (app->tcp_sock >= 0) {
                    app->call_stage = CALL_STAGE_HANDSHAKING;
                    app->at.state = MODEM_STATE_HANDSHAKING;
                    send_audio_cmd(app, AUDIO_CMD_HANDSHAKE, NULL);
                } else {
                    app->call_stage = CALL_STAGE_FAIL_TONE;
                    send_audio_cmd(app,
                                   (app->pending_fail_result == MODEM_RES_BUSY)
                                       ? AUDIO_CMD_BUSY : AUDIO_CMD_REORDER,
                                   NULL);
                }
            }
            break;

        case CALL_STAGE_HANDSHAKING:
            if (app->audio_seq_done) {
                uint32_t bps = modem_at_get_target_bps(&app->at);
                bool use_telnet = app->dial_raw_override ? false : app->at.active.telnet_mode;
                modem_telnet_init(&app->telnet, use_telnet);
                modem_pacer_init(&app->pacer, bps, now_us);
                modem_escape_init(&app->escape, now_us);

                app->carrier_detect = true;
                app->call_stage = CALL_STAGE_ONLINE;
                app->at.state = MODEM_STATE_ONLINE;

                if (app->at.active.speaker_mode == 2 && bps == 300) {
                    send_audio_cmd(app, AUDIO_CMD_CARRIER_DATA_FSK, NULL);
                } else {
                    send_audio_cmd(app, AUDIO_CMD_STOP, NULL);
                }
                modem_at_emit_result(&app->at, MODEM_RES_CONNECT, bps);
            }
            break;

        case CALL_STAGE_FAIL_TONE:
            if (app->audio_seq_done) {
                modem_result_t r = app->pending_fail_result;
                close_active_call(app);
                modem_at_emit_result(&app->at, r, 0);
            }
            break;

        default:
            break;
        }

        /* 3. Read bytes from Host DTE (UART1) */
        int nread = uart_read_bytes(RS232_UART_NUM, rx_buf, sizeof(rx_buf), 0);
        if (nread > 0) {
            app->sd_led_off_us = now_us + (MODEM_LED_PULSE_MS * 1000ULL);

            /* Any keypress while dialing or handshaking aborts the call attempt */
            if (app->at.state == MODEM_STATE_DIALING || app->at.state == MODEM_STATE_HANDSHAKING) {
                close_active_call(app);
                modem_at_emit_result(&app->at, MODEM_RES_NO_CARRIER, 0);
            } else if (app->at.state == MODEM_STATE_COMMAND ||
                       app->at.state == MODEM_STATE_ONLINE_COMMAND) {
                for (int i = 0; i < nread; i++) {
                    modem_at_feed_char(&app->at, rx_buf[i]);
                }
            } else if (app->at.state == MODEM_STATE_ONLINE && app->tcp_sock >= 0) {
                uint8_t s2  = app->at.active.sregs[SREG_ESCAPE_CHAR];
                uint8_t s12 = app->at.active.sregs[SREG_ESCAPE_GUARD_20MS];

                for (int i = 0; i < nread; i++) {
                    uint8_t fwd[4];
                    size_t fwd_len = modem_escape_feed_byte(&app->escape, rx_buf[i], now_us, s2, s12, fwd);
                    if (fwd_len > 0) {
                        uint8_t formatted[8];
                        size_t net_len = modem_telnet_format_serial_tx(&app->telnet, fwd, fwd_len,
                                                                       formatted, sizeof(formatted));
                        if (net_len > 0) {
                            send(app->tcp_sock, formatted, net_len, 0);
                        }
                    }
                }
            }
        }

        /* 4. Check TIES +++ Post-Guard Timer & Paced Network RX when ONLINE */
        if (app->at.state == MODEM_STATE_ONLINE && app->tcp_sock >= 0) {
            uint8_t s2  = app->at.active.sregs[SREG_ESCAPE_CHAR];
            uint8_t s12 = app->at.active.sregs[SREG_ESCAPE_GUARD_20MS];
            uint8_t flush_buf[3];
            size_t flush_len = 0;

            if (modem_escape_check_timer(&app->escape, now_us, s2, s12, flush_buf, &flush_len)) {
                app->at.state = MODEM_STATE_ONLINE_COMMAND;
                modem_at_emit_result(&app->at, MODEM_RES_OK, 0);
            } else if (flush_len > 0) {
                uint8_t formatted[6];
                size_t net_len = modem_telnet_format_serial_tx(&app->telnet, flush_buf, flush_len,
                                                               formatted, sizeof(formatted));
                send(app->tcp_sock, formatted, net_len, 0);
            }

            /* Token-Bucket Paced Read from Remote BBS */
            size_t quota = modem_pacer_available_bytes(&app->pacer, now_us);
            if (quota > sizeof(net_buf)) {
                quota = sizeof(net_buf);
            }
            if (quota > 0) {
                int r = recv(app->tcp_sock, net_buf, quota, 0);
                if (r > 0) {
                    modem_pacer_consume_bytes(&app->pacer, (size_t)r);
                    size_t s_len = 0, rep_len = 0;
                    modem_telnet_process_net_rx(&app->telnet,
                                                net_buf, (size_t)r,
                                                serial_out, sizeof(serial_out), &s_len,
                                                net_reply, sizeof(net_reply), &rep_len);
                    if (rep_len > 0) {
                        send(app->tcp_sock, net_reply, rep_len, 0);
                    }
                    if (s_len > 0) {
                        serial_write_bytes(app, serial_out, s_len);
                    }
                } else if (r == 0 || (r < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
                    /* Remote BBS closed TCP connection */
                    close_active_call(app);
                    modem_at_emit_result(&app->at, MODEM_RES_NO_CARRIER, 0);
                }
            }
        }

        /* 5. Refresh DCE hardware lines & front-panel LEDs */
        hw_refresh_dce_and_leds(app, now_us);
        vTaskDelay(pdMS_TO_TICKS(1));
    }
}

void app_main(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ESP_ERROR_CHECK(nvs_flash_init());
    }

    memset(&g_app, 0, sizeof(g_app));
    g_app.tcp_sock = -1;
    g_app.listen_sock = -1;
    g_app.pending_accept_sock = -1;
    g_app.audio_cmd_q = xQueueCreate(8, sizeof(audio_cmd_t));

    modem_at_callbacks_t cbs = {
        .emit_tx           = cb_emit_tx,
        .on_dial           = cb_on_dial,
        .on_answer         = cb_on_answer,
        .on_hangup         = cb_on_hangup,
        .on_return_online  = cb_on_return_online,
        .on_save_profile   = cb_on_save_profile,
        .on_load_profile   = cb_on_load_profile,
        .on_save_phonebook = cb_on_save_phonebook,
        .on_wifi_connect   = cb_on_wifi_connect,
        .on_wifi_status    = cb_on_wifi_status
    };
    modem_at_init(&g_app.at, &cbs, &g_app);

    /* Load saved Profile 0 and phonebook slots from NVS if present */
    cb_on_load_profile(&g_app, 0, &g_app.at.active);

    hw_gpio_init();
    hw_uart_init(g_app.at.active.dte_baud);

    /* Pin DSP Synthesizer to Core 1 and Protocol/Serial Engine to Core 0 */
    xTaskCreatePinnedToCore(dsp_audio_task, "dsp_audio", 6144, &g_app, 18, NULL, 1);
    xTaskCreatePinnedToCore(protocol_io_task, "proto_io", 8192, &g_app, 10, NULL, 0);
}
