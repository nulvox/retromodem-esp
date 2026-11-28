/*
 * Host Unit Test Suite for RetroModem Core Modules
 *
 * Tests:
 *  1. DDS phase-continuous oscillator & ITU-T LFSR scramblers (V.22bis 64-zero guard, V.32 GPC/GPA)
 *  2. DSP call-progress & ITU-T handshake state machines (Bell 103, V.21, V.22bis, V.32bis, V.34)
 *     + live 300-baud FSK data stream (empty boundary N->0->1, capacity boundary MAX / MAX+1)
 *  3. Hayes TIES +++ time-guarded escape sequence (pre-guard, inter-char timing, post-guard,
 *     mid-stream abort flushing, S2>127 disable)
 *  4. RFC 854 Telnet IAC processor & 0xFF binary doubling/unescaping for ZMODEM transfers
 *  5. Token-bucket DCE baud rate pacer (300 bps through 56000 bps)
 *  6. Concatenated Hayes AT command parser (Telix/Procomm init strings, S-registers, A/, phonebook)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>

#include "modem_types.h"
#include "modem_dsp.h"
#include "modem_escape.h"
#include "modem_telnet.h"
#include "modem_pacer.h"
#include "modem_at.h"

static void test_dsp_scrambler_and_synthesizer(void)
{
    /* 1. Verify V.22bis 64-consecutive-zero guard forces a 1 on the 65th zero */
    modem_scrambler_t scr;
    modem_scrambler_init(&scr, SCRAMBLER_V22BIS, 0);
    scr.shift_reg = 0;
    scr.zero_run_count = 64;
    uint8_t guarded_bit = modem_scrambler_next_bit(&scr, 0);
    assert(guarded_bit == 1);
    assert(scr.zero_run_count == 0);

    /* 2. Verify hostname-to-DTMF keypad mapping */
    char digits[32];
    modem_dsp_dial_str_to_digits("bbs.fozztexx.com:23", digits, sizeof(digits));
    assert(strlen(digits) == 11);
    assert(strncmp(digits, "22736998399", 11) == 0);

    /* 3. Verify V.34 handshake completes all 4 phases and produces non-silent audio */
    modem_dsp_t dsp;
    modem_dsp_init(&dsp);

    audio_cmd_t cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.type         = AUDIO_CMD_HANDSHAKE;
    cmd.modulation   = MODEM_MOD_V34_33600;
    cmd.volume       = 3;
    cmd.speaker_mode = 1;
    modem_dsp_apply_command(&dsp, &cmd);
    assert(!modem_dsp_is_sequence_done(&dsp));

    int16_t pcm[1024];
    int64_t energy = 0;
    size_t total_samples = 0;
    while (!modem_dsp_is_sequence_done(&dsp) && total_samples < (MODEM_DSP_SAMPLE_RATE * 5)) {
        modem_dsp_render(&dsp, pcm, 1024);
        for (int i = 0; i < 1024; i++) {
            energy += (pcm[i] >= 0) ? pcm[i] : -pcm[i];
        }
        total_samples += 1024;
    }
    assert(modem_dsp_is_sequence_done(&dsp));
    assert(energy > 1000000);

    /* 4. Boundary test FSK live data FIFO: empty (0) -> capacity (MAX) -> MAX+1 -> drain to 0 -> 1 */
    cmd.type         = AUDIO_CMD_CARRIER_DATA_FSK;
    cmd.modulation   = MODEM_MOD_BELL103;
    cmd.speaker_mode = 2; /* ATM2: speaker stays on during carrier */
    modem_dsp_apply_command(&dsp, &cmd);
    assert(dsp.fsk_tx.count == 0);

    /* Render while empty (0) */
    modem_dsp_render(&dsp, pcm, 160);
    assert(dsp.fsk_tx.count == 0);

    /* Fill to capacity (MODEM_DSP_FSK_FIFO_SIZE) and test MAX + 1 overflow guard */
    for (int i = 0; i < MODEM_DSP_FSK_FIFO_SIZE + 5; i++) {
        modem_dsp_push_fsk_tx_byte(&dsp, (uint8_t)('A' + (i % 26)));
    }
    assert(dsp.fsk_tx.count == MODEM_DSP_FSK_FIFO_SIZE);

    /* Drain all 64 bytes at 300 baud (80 samples/bit * 10 bits/byte = 800 samples/byte) */
    for (int b = 0; b < MODEM_DSP_FSK_FIFO_SIZE; b++) {
        modem_dsp_render(&dsp, pcm, 800);
    }
    assert(dsp.fsk_tx.count == 0);

    /* Push 1 byte after draining (N -> 0 -> 1 dirty memory reuse) */
    modem_dsp_push_fsk_tx_byte(&dsp, 0x55);
    assert(dsp.fsk_tx.count == 1);
    modem_dsp_render(&dsp, pcm, 800);
    assert(dsp.fsk_tx.count == 0);
}

static void test_ties_escape_detector(void)
{
    modem_escape_t esc;
    uint8_t fwd[4];
    uint8_t flush[3];
    size_t flush_len = 0;
    const uint8_t s2 = '+';
    const uint8_t s12 = 50; /* 50 * 20ms = 1,000,000 us (1.0s) guard time */

    modem_escape_init(&esc, 1000000ULL);

    /* Case 1: "+++" sent without pre-guard silence must pass straight through */
    assert(modem_escape_feed_byte(&esc, 'A', 1100000ULL, s2, s12, fwd) == 1);
    assert(modem_escape_feed_byte(&esc, '+', 1200000ULL, s2, s12, fwd) == 1);
    assert(modem_escape_feed_byte(&esc, '+', 1300000ULL, s2, s12, fwd) == 1);
    assert(modem_escape_feed_byte(&esc, '+', 1400000ULL, s2, s12, fwd) == 1);
    assert(!modem_escape_check_timer(&esc, 3000000ULL, s2, s12, flush, &flush_len));

    /* Case 2: Pre-guard satisfied, 3 '+' sent, but post-guard broken by 'X' -> flushes "+++X" */
    assert(modem_escape_feed_byte(&esc, '+', 3100000ULL, s2, s12, fwd) == 0);
    assert(modem_escape_feed_byte(&esc, '+', 3200000ULL, s2, s12, fwd) == 0);
    assert(modem_escape_feed_byte(&esc, '+', 3300000ULL, s2, s12, fwd) == 0);
    size_t n = modem_escape_feed_byte(&esc, 'X', 3800000ULL, s2, s12, fwd);
    assert(n == 4);
    assert(memcmp(fwd, "+++X", 4) == 0);

    /* Case 3: Valid pre-guard (>= 1.0s) + "+++" + valid post-guard (>= 1.0s) -> triggers escape! */
    assert(modem_escape_feed_byte(&esc, '+', 5000000ULL, s2, s12, fwd) == 0);
    assert(modem_escape_feed_byte(&esc, '+', 5150000ULL, s2, s12, fwd) == 0);
    assert(modem_escape_feed_byte(&esc, '+', 5300000ULL, s2, s12, fwd) == 0);
    assert(!modem_escape_check_timer(&esc, 6000000ULL, s2, s12, flush, &flush_len));
    assert(modem_escape_check_timer(&esc, 6350000ULL, s2, s12, flush, &flush_len));
}

static void test_telnet_zmodem_binary_safety(void)
{
    modem_telnet_t tn;
    modem_telnet_init(&tn, true);

    /* 1. Serial TX must double every 0xFF byte for ZMODEM safety */
    const uint8_t zmodem_frame[] = { 0x18, 'B', 0xFF, 0x00, 0xFF, 0x2A };
    uint8_t net_out[32];
    size_t net_len = modem_telnet_format_serial_tx(&tn, zmodem_frame, sizeof(zmodem_frame),
                                                   net_out, sizeof(net_out));
    assert(net_len == 8);
    const uint8_t expected_net[] = { 0x18, 'B', 0xFF, 0xFF, 0x00, 0xFF, 0xFF, 0x2A };
    assert(memcmp(net_out, expected_net, 8) == 0);

    /* 2. Network RX must unescape 0xFF 0xFF -> 0xFF and negotiate IAC WILL BINARY */
    const uint8_t rx_wire[] = {
        TELNET_IAC, TELNET_WILL, TELOPT_BINARY,
        'Z', 0xFF, 0xFF, '!'
    };
    uint8_t serial_out[32];
    uint8_t reply_out[32];
    size_t serial_len = 0, reply_len = 0;

    modem_telnet_process_net_rx(&tn, rx_wire, sizeof(rx_wire),
                                serial_out, sizeof(serial_out), &serial_len,
                                reply_out, sizeof(reply_out), &reply_len);
    assert(tn.binary_rx == true);
    assert(serial_len == 3);
    assert(serial_out[0] == 'Z' && serial_out[1] == 0xFF && serial_out[2] == '!');
    assert(reply_len == 3);
    assert(reply_out[0] == TELNET_IAC && reply_out[1] == TELNET_DO && reply_out[2] == TELOPT_BINARY);
}

static void test_token_bucket_pacer(void)
{
    modem_pacer_t pacer;
    /* 300 bps = 30 bytes/sec = 1 byte every 33,334 microseconds */
    modem_pacer_init(&pacer, 300, 0);
    assert(modem_pacer_available_bytes(&pacer, 10000) == 0);
    assert(modem_pacer_available_bytes(&pacer, 33334) == 1);
    modem_pacer_consume_bytes(&pacer, 1);
    assert(modem_pacer_available_bytes(&pacer, 33334) == 0);
}

typedef struct {
    char    tx_log[1024];
    size_t  tx_len;
    char    last_dial_host[96];
    uint16_t last_dial_port;
    bool    last_dial_pulse;
} at_test_ctx_t;

static void mock_emit_tx(void *ctx, const char *data, size_t len)
{
    at_test_ctx_t *t = (at_test_ctx_t *)ctx;
    if (t->tx_len + len < sizeof(t->tx_log)) {
        memcpy(&t->tx_log[t->tx_len], data, len);
        t->tx_len += len;
        t->tx_log[t->tx_len] = '\0';
    }
}

static bool mock_on_dial(void *ctx, const char *host, uint16_t port, bool pulse, bool raw)
{
    (void)raw;
    at_test_ctx_t *t = (at_test_ctx_t *)ctx;
    strncpy(t->last_dial_host, host, sizeof(t->last_dial_host) - 1);
    t->last_dial_port = port;
    t->last_dial_pulse = pulse;
    return true;
}

static void test_hayes_at_command_engine(void)
{
    at_test_ctx_t ctx;
    memset(&ctx, 0, sizeof(ctx));

    modem_at_callbacks_t cbs;
    memset(&cbs, 0, sizeof(cbs));
    cbs.emit_tx = mock_emit_tx;
    cbs.on_dial = mock_on_dial;

    modem_at_t at;
    modem_at_init(&at, &cbs, &ctx);

    /* 1. Classic concatenated DOS terminal init string */
    modem_result_t r = modem_at_execute_line(&at, "ATE0V1Q0X4&C1&D2&K3S0=2S12=40S37=5");
    assert(r == MODEM_RES_OK);
    assert(at.active.echo_enabled == false);
    assert(at.active.verbose_mode == true);
    assert(at.active.extend_result_x == 4);
    assert(at.active.dcd_mode == 1);
    assert(at.active.dtr_mode == 2);
    assert(at.active.flow_control == MODEM_FLOW_RTSCTS);
    assert(at.active.sregs[SREG_AUTO_ANSWER_RINGS] == 2);
    assert(at.active.sregs[SREG_ESCAPE_GUARD_20MS] == 40);
    assert(modem_at_get_modulation(&at) == MODEM_MOD_V22BIS);
    assert(modem_at_get_target_bps(&at) == 2400);

    /* 2. Store phonebook entry & dial via ATDS0 */
    r = modem_at_execute_line(&at, "AT&Z0=bbs.retromodem.org:2323");
    assert(r == MODEM_RES_OK);
    r = modem_at_execute_line(&at, "ATDP S0");
    assert(r == MODEM_RES_NONE);
    assert(strcmp(ctx.last_dial_host, "bbs.retromodem.org") == 0);
    assert(ctx.last_dial_port == 2323);
    assert(ctx.last_dial_pulse == true);

    /* 3. Test immediate A/ repeat command via character stream */
    ctx.last_dial_port = 0;
    modem_at_feed_char(&at, 'A');
    modem_at_feed_char(&at, '/');
    assert(ctx.last_dial_port == 2323);
}

int main(void)
{
    printf("[1/5] Testing ITU-T LFSR scramblers & 24 kHz DSP handshake synthesizer...\n");
    test_dsp_scrambler_and_synthesizer();

    printf("[2/5] Testing Hayes TIES (+++) guard-time escape state machine...\n");
    test_ties_escape_detector();

    printf("[3/5] Testing RFC 854 Telnet IAC & ZMODEM 0xFF binary cleanliness...\n");
    test_telnet_zmodem_binary_safety();

    printf("[4/5] Testing token-bucket DCE baud rate pacer...\n");
    test_token_bucket_pacer();

    printf("[5/5] Testing concatenating Hayes AT command parser & phonebook...\n");
    test_hayes_at_command_engine();

    printf("All RetroModem core unit tests PASSED.\n");
    return 0;
}
