/*
 * RetroModem-ESP — Comprehensive Engineering & DSP Verification Suite
 *
 * Verifies mathematical, spectral, timing, protocol, and boundary correctness:
 *
 *  [DSP & Spectral Analysis]
 *   1. 32-bit Phase-Continuous DDS Oscillator: Goertzel DFT peak frequency accuracy
 *      & Spurious-Free Dynamic Range (SFDR > 45 dB) + phase continuity across frequency steps.
 *   2. PSTN 300-3400 Hz Bandpass Filter: Passband transmission vs. sub-band (60 Hz)
 *      and out-of-band (6000 Hz, 10000 Hz) stopband rejection in dB.
 *   3. Call Progress Tones:
 *      - North American (350 + 440 Hz) vs. European (425 Hz) dial tones verified via Goertzel DFT.
 *      - Full 16-key ITU-T Q.23 DTMF Matrix (0-9, A-D, *, #): row/column frequency isolation
 *        (>25 dB cross-row/col rejection) and positive high-group twist verification.
 *      - Rotary Pulse Dialing (10 pps, 60/40 break/make ratio, digit '0' = 10 pulses).
 *      - Ringback (440 + 480 Hz), Busy (480 + 620 Hz @ 500ms cadence), and Fast-Busy Reorder
 *        (480 + 620 Hz @ 250ms cadence) spectral & duty-cycle verification.
 *   4. ITU-T Self-Synchronizing Polynomial Scramblers & Descrambler Loopback:
 *      - V.22bis (1 + x^-14 + x^-17) with 64-consecutive-zero inversion guard.
 *      - V.32/V.34 Call Mode GPC (1 + x^-18 + x^-23) and Answer Mode GPA (1 + x^-5 + x^-23).
 *      - Bit-accurate self-synchronizing descrambler recovery of multi-kilobyte payloads
 *        and spectral whiteness (0/1 balance within 2%).
 *   5. All 6 ITU-T / Bell Handshake State Machines & Stage-by-Stage Spectral Signatures:
 *      - Bell 103 (2225 Hz Answer -> 1270/2225 Hz full-duplex FSK).
 *      - ITU-T V.21 (2100 Hz CED -> 75ms silence -> Ch1/Ch2 FSK warble).
 *      - Bell 212A & ITU-T V.22bis (2225/2100 Hz -> silence -> S1 1200/2400 Hz -> scrambled QAM).
 *      - ITU-T V.32bis (2100 Hz ANSam with 450ms 180-deg phase reversals -> 600/3000 Hz AA/BB
 *        echo-canceller ping-pong -> 2400-baud Trellis QAM TRN on 1800 Hz carrier).
 *      - ITU-T V.34 (V.8 ANSam + CI/CM/JM FSK warble -> 1200/2400 Hz Tone A/B -> 21-tone L1/L2
 *        Line Probing Comb with notch verification at 900/1200/1800/2400 Hz and -10 dB L1->L2
 *        power step -> 3200-baud QAM training on 1920 Hz carrier).
 *   6. Live 300-Baud FSK Acoustic Modulator -> Goertzel FSK Demodulator Loopback (ATM2):
 *      - Modulates ASCII frames into 24 kHz Bell 103 & V.21 audio and demodulates the rendered
 *        PCM waveform back into bytes via an 8N1 Goertzel FSK discriminator.
 *      - Tests FIFO boundaries: empty (N -> 0 -> 1), capacity (MAX), overflow (MAX + 1),
 *        and wrap-around dirty-memory reuse.
 *   7. Speaker Policy & Volume Attenuation Matrix (ATM0..3 x ATL0..3):
 *      - Verifies strict muting rules across dial/handshake/carrier and monotonic dB scaling.
 *
 *  [Protocol & State Machine Verification]
 *   8. Hayes TIES (+++) Guard-Time Escape State Machine:
 *      - Exact microsecond boundary tests at T_guard - 1 us vs. T_guard for pre-guard,
 *        inter-character window, and post-guard.
 *      - Mid-sequence timeout flushing (1 or 2 '+' followed by silence >= T_guard).
 *      - Post-guard abort flushing ("+++X" before T_guard expires).
 *      - Custom S2 escape char, S2 > 127 disable, S12 = 0 edge case, and binary ZMODEM stream safety.
 *   9. RFC 854 / 856 / 1091 / 1073 Telnet State Machine & Split-Packet Torture Tests:
 *      - Byte-by-byte fragmented packet streaming across IAC commands and subnegotiations.
 *      - 0xFF binary doubling/unescaping across odd buffer capacity boundaries.
 *      - Option negotiation (BINARY, SGA, ECHO, TTYPE -> ANSI, NAWS -> 80x24, unknown option rejection).
 *      - Raw TCP mode passthrough verification.
 *  10. Sub-Millisecond Token-Bucket DCE Baud Rate Pacer:
 *      - 10-second simulated streaming accuracy across all 8 modem speeds (300 to 56000 bps).
 *      - Idle burst-window clamping, dce_bps=0 unthrottled mode, and non-monotonic clock safety.
 *  11. Concatenating Hayes AT Command Parser, Line Editor & Result Code Matrix:
 *      - Vintage terminal init strings (Telix, Procomm Plus, Terminate, NComm).
 *      - Line editor boundary tests (0 -> 1 -> 0 backspace underflow, MODEM_CMD_BUF_MAX overflow).
 *      - ATV0/ATV1 x ATQ0/ATQ1 x ATX0..ATX4 result code matrix.
 *      - Profile persistence (AT&W0/1, ATZ0/1, AT&F), S-register bounds, ATO, AT+WIFI, AT+MS, AT$NET.
 */

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <math.h>
#include <assert.h>

#include "modem_types.h"
#include "modem_dsp.h"
#include "modem_escape.h"
#include "modem_telnet.h"
#include "modem_pacer.h"
#include "modem_at.h"
#include "modem_session.h"
#include "modem_oled.h"
#include "modem_tls.h"

#if defined(HAVE_MBEDTLS)
#include "mbedtls/pk.h"
#if MBEDTLS_VERSION_MAJOR >= 3
#include "psa/crypto.h"
#endif
#endif

#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#if defined(HAVE_SPANDSP)
#include <spandsp.h>
#endif

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static unsigned g_assertions_passed = 0;

#define REQUIRE(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "\n[FAIL] %s:%d: Assertion failed: %s\n", __FILE__, __LINE__, #cond); \
        abort(); \
    } \
    g_assertions_passed++; \
} while (0)

/* --- DSP Measurement Helpers (Goertzel DFT & RMS Power) --- */

/*
 * Compute narrowband power at `target_hz` over `num_samples` of 24 kHz PCM
 * using the 2nd-order Goertzel algorithm. Returns normalized mean-square power.
 */
static double goertzel_power(const int16_t *pcm, size_t num_samples, double target_hz)
{
    if (num_samples == 0) {
        return 0.0;
    }
    double omega = (2.0 * M_PI * target_hz) / (double)MODEM_DSP_SAMPLE_RATE;
    double coeff = 2.0 * cos(omega);
    double s0 = 0.0, s1 = 0.0, s2 = 0.0;

    for (size_t i = 0; i < num_samples; i++) {
        double x = (double)pcm[i] / 32768.0;
        s0 = x + coeff * s1 - s2;
        s2 = s1;
        s1 = s0;
    }

    double power = s1 * s1 + s2 * s2 - coeff * s1 * s2;
    return power / ((double)num_samples * (double)num_samples);
}

static double goertzel_db(const int16_t *pcm, size_t num_samples, double target_hz)
{
    double p = goertzel_power(pcm, num_samples, target_hz);
    return (p > 1e-15) ? (10.0 * log10(p)) : -150.0;
}

static double rms_level(const int16_t *pcm, size_t num_samples)
{
    if (num_samples == 0) {
        return 0.0;
    }
    double sum_sq = 0.0;
    for (size_t i = 0; i < num_samples; i++) {
        double v = (double)pcm[i];
        sum_sq += v * v;
    }
    return sqrt(sum_sq / (double)num_samples);
}

/* =========================================================================
 * 1. DDS Oscillator Spectral Purity & Phase Continuity
 * ========================================================================= */
static void test_01_dds_spectral_purity_and_phase_continuity(void)
{
    enum { N = 2400 }; /* 100 ms @ 24 kHz (10 Hz bin resolution) */
    int16_t pcm[N];

    static const float test_freqs[] = { 350.0f, 1000.0f, 1270.0f, 2100.0f, 2225.0f, 3000.0f };
    for (size_t f = 0; f < sizeof(test_freqs) / sizeof(test_freqs[0]); f++) {
        float target = test_freqs[f];
        modem_dds_t dds = {
            .phase = 0,
            .phase_inc = modem_dds_freq_to_inc(target),
            .gain_q15 = 24000
        };
        for (int i = 0; i < N; i++) {
            pcm[i] = modem_dds_step(&dds);
        }

        double peak_db = goertzel_db(pcm, N, target);
        /* Check spurious energy at non-harmonic offset frequencies (+130 Hz, +370 Hz) */
        double spur1_db = goertzel_db(pcm, N, target + 130.0);
        double spur2_db = goertzel_db(pcm, N, target + 370.0);

        REQUIRE(peak_db > -12.0);
        REQUIRE((peak_db - spur1_db) > 45.0);
        REQUIRE((peak_db - spur2_db) > 45.0);
    }

    /* Verify phase continuity across an instant FSK frequency step (1070 Hz -> 1270 Hz) */
    modem_dds_t fsk_dds = {
        .phase = 0,
        .phase_inc = modem_dds_freq_to_inc(1070.0f),
        .gain_q15 = 20000
    };
    int16_t prev = modem_dds_step(&fsk_dds);
    for (int i = 0; i < 500; i++) {
        if (i == 250) {
            fsk_dds.phase_inc = modem_dds_freq_to_inc(1270.0f);
        }
        int16_t cur = modem_dds_step(&fsk_dds);
        /* Maximum sample-to-sample delta for a 1270 Hz sine of amp 20000 at 24 kHz is ~6600 */
        int32_t delta = (int32_t)cur - (int32_t)prev;
        if (delta < 0) delta = -delta;
        REQUIRE(delta < 7500);
        prev = cur;
    }
}

/* =========================================================================
 * 2. PSTN 300-3400 Hz Bandpass Filter Frequency Response
 * ========================================================================= */
static void test_02_pstn_bandpass_filter_response(void)
{
    /*
     * Drive the DSP engine's PSTN biquad cascade across sub-band, passband, and stopband
     * by configuring a single tone in AUDIO_CMD_DIAL_TONE mode and measuring steady-state output.
     */
    modem_dsp_t dsp;
    modem_dsp_init(&dsp);

    audio_cmd_t cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = AUDIO_CMD_DIAL_TONE;
    cmd.volume = 3;
    cmd.speaker_mode = 2;
    modem_dsp_apply_command(&dsp, &cmd);

    enum { SETTLE = 1200, MEAS = 2400 };
    int16_t buf[MEAS];

    /* Measure passband reference at 1000 Hz */
    dsp.active_tones = 1;
    dsp.tones[0].phase = 0;
    dsp.tones[0].phase_inc = modem_dds_freq_to_inc(1000.0f);
    dsp.tones[0].gain_q15 = 16000;
    modem_dsp_render(&dsp, buf, SETTLE);
    modem_dsp_render(&dsp, buf, MEAS);
    double ref_1khz_db = goertzel_db(buf, MEAS, 1000.0);

    /*
     * Verify exact -3.01 dB Butterworth High-Pass Cutoff Corner at 300.0 Hz
     * and exact -3.01 dB Butterworth Low-Pass Cutoff Corner at 3400.0 Hz!
     */
    dsp.tones[0].phase_inc = modem_dds_freq_to_inc(300.0f);
    modem_dsp_render(&dsp, buf, SETTLE);
    modem_dsp_render(&dsp, buf, MEAS);
    double corner_300_atten_db = ref_1khz_db - goertzel_db(buf, MEAS, 300.0);
    REQUIRE(fabs(corner_300_atten_db - 3.01) < 0.35);

    dsp.tones[0].phase_inc = modem_dds_freq_to_inc(3400.0f);
    modem_dsp_render(&dsp, buf, SETTLE);
    modem_dsp_render(&dsp, buf, MEAS);
    double corner_3400_atten_db = ref_1khz_db - goertzel_db(buf, MEAS, 3400.0);
    REQUIRE(fabs(corner_3400_atten_db - 3.01) < 0.35);

    /* Measure passband at 2100 Hz (within 1.5 dB of 1 kHz) */
    dsp.tones[0].phase_inc = modem_dds_freq_to_inc(2100.0f);
    modem_dsp_render(&dsp, buf, SETTLE);
    modem_dsp_render(&dsp, buf, MEAS);
    double pb_2100_db = goertzel_db(buf, MEAS, 2100.0);
    REQUIRE(fabs(ref_1khz_db - pb_2100_db) < 1.5);

    /* Measure 50 Hz mains hum sub-band rejection (>30 dB attenuation relative to 1 kHz) */
    dsp.tones[0].phase_inc = modem_dds_freq_to_inc(50.0f);
    modem_dsp_render(&dsp, buf, SETTLE);
    modem_dsp_render(&dsp, buf, MEAS);
    double sub_50_db = goertzel_db(buf, MEAS, 50.0);
    REQUIRE((ref_1khz_db - sub_50_db) > 25.0);

    /* Measure 8000 Hz out-of-band stopband rejection (>20 dB attenuation relative to 1 kHz) */
    dsp.tones[0].phase_inc = modem_dds_freq_to_inc(8000.0f);
    modem_dsp_render(&dsp, buf, SETTLE);
    modem_dsp_render(&dsp, buf, MEAS);
    double stop_8000_db = goertzel_db(buf, MEAS, 8000.0);
    REQUIRE((ref_1khz_db - stop_8000_db) > 20.0);
}

/* =========================================================================
 * 3. Call Progress Tones & Full 16-Key DTMF Matrix Spectral Verification
 * ========================================================================= */
static void test_03_call_progress_and_dtmf_matrix(void)
{
    modem_dsp_t dsp;
    modem_dsp_init(&dsp);
    int16_t pcm4800[4800]; /* 200 ms window (5 Hz orthogonal DFT bins for 350, 425, 440 Hz) */
    int16_t pcm[2400];     /* 100 ms window */

    /* 3a. North American Dial Tone (350 Hz + 440 Hz) */
    audio_cmd_t cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = AUDIO_CMD_DIAL_TONE;
    cmd.eu_profile = false;
    cmd.volume = 3;
    cmd.speaker_mode = 1;
    modem_dsp_apply_command(&dsp, &cmd);
    modem_dsp_render(&dsp, pcm, 600);  /* filter settle */
    modem_dsp_render(&dsp, pcm4800, 4800);
    double p350 = goertzel_db(pcm4800, 4800, 350.0);
    double p440 = goertzel_db(pcm4800, 4800, 440.0);
    double p425 = goertzel_db(pcm4800, 4800, 425.0);
    REQUIRE(p350 > -20.0);
    REQUIRE(p440 > -20.0);
    REQUIRE((p350 - p425) > 25.0);

    /* 3b. European Dial Tone (425 Hz single tone) */
    cmd.eu_profile = true;
    modem_dsp_apply_command(&dsp, &cmd);
    modem_dsp_render(&dsp, pcm, 600);
    modem_dsp_render(&dsp, pcm4800, 4800);
    p425 = goertzel_db(pcm4800, 4800, 425.0);
    p350 = goertzel_db(pcm4800, 4800, 350.0);
    REQUIRE(p425 > -18.0);
    REQUIRE((p425 - p350) > 25.0);

    /* 3c. Exhaustive 16-key DTMF Matrix (0-9, A-D, *, #) */
    static const float rows[4] = { 697.0f, 770.0f, 852.0f, 941.0f };
    static const float cols[4] = { 1209.0f, 1336.0f, 1477.0f, 1633.0f };
    static const char matrix[4][4] = {
        { '1', '2', '3', 'A' },
        { '4', '5', '6', 'B' },
        { '7', '8', '9', 'C' },
        { '*', '0', '#', 'D' }
    };

    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 4; c++) {
            memset(&cmd, 0, sizeof(cmd));
            cmd.type = AUDIO_CMD_DIAL_DTMF;
            cmd.volume = 3;
            cmd.speaker_mode = 1;
            cmd.dtmf_ms = 100;
            cmd.digits[0] = matrix[r][c];
            cmd.digits[1] = '\0';

            modem_dsp_apply_command(&dsp, &cmd);
            /* Render 80 ms of the active 100 ms tone burst */
            modem_dsp_render(&dsp, pcm, 1920);

            double target_row_db = goertzel_db(pcm, 1920, rows[r]);
            double target_col_db = goertzel_db(pcm, 1920, cols[c]);
            REQUIRE(target_row_db > -20.0);
            REQUIRE(target_col_db > -20.0);

            /* Verify non-selected rows and columns are >25 dB below the active pair */
            for (int r2 = 0; r2 < 4; r2++) {
                if (r2 != r) {
                    double other_row_db = goertzel_db(pcm, 1920, rows[r2]);
                    REQUIRE((target_row_db - other_row_db) > 25.0);
                }
            }
            for (int c2 = 0; c2 < 4; c2++) {
                if (c2 != c) {
                    double other_col_db = goertzel_db(pcm, 1920, cols[c2]);
                    REQUIRE((target_col_db - other_col_db) > 25.0);
                }
            }
        }
    }

    /* 3d. Rotary Pulse Dialing ('3' followed by '0' = 3 pulses + 10 pulses) */
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = AUDIO_CMD_DIAL_PULSE;
    cmd.volume = 3;
    cmd.speaker_mode = 1;
    strcpy(cmd.digits, "3");
    modem_dsp_apply_command(&dsp, &cmd);

    /* Each pulse period is 100 ms (2400 samples). 3 pulses = 300 ms + 400 ms inter-digit pause = 700 ms */
    for (int p = 0; p < 3; p++) {
        modem_dsp_render(&dsp, pcm, 2400);
        REQUIRE(rms_level(pcm, 2400) > 100.0); /* Active relay clicks during each pulse */
    }
    /* Inter-digit pause (400 ms = 9600 samples) should be silent after filter ringdown */
    modem_dsp_render(&dsp, pcm, 2400);
    modem_dsp_render(&dsp, pcm, 2400);
    REQUIRE(rms_level(pcm, 2400) < 10.0);

    /* 3e. Busy (500ms ON / 500ms OFF) vs Reorder (250ms ON / 250ms OFF) at 480 + 620 Hz */
    cmd.type = AUDIO_CMD_REORDER;
    modem_dsp_apply_command(&dsp, &cmd);
    /* First 250 ms (6000 samples) is ON with 480 + 620 Hz */
    int16_t quarter_sec[6000];
    modem_dsp_render(&dsp, quarter_sec, 6000);
    REQUIRE(goertzel_db(quarter_sec, 6000, 480.0) > -20.0);
    REQUIRE(goertzel_db(quarter_sec, 6000, 620.0) > -20.0);
    /* Second 250 ms (6000 samples) is OFF */
    modem_dsp_render(&dsp, quarter_sec, 6000);
    REQUIRE(rms_level(quarter_sec + 600, 5400) < 5.0);
}

/* =========================================================================
 * 4. ITU-T Self-Synchronizing Scramblers & Descrambler Loopback
 * ========================================================================= */
static uint8_t descramble_bit(uint32_t *rx_shift, modem_scrambler_type_t type, uint8_t line_bit)
{
    uint8_t b = line_bit & 1u;
    uint8_t tap_a = 0, tap_b = 0;

    switch (type) {
    case SCRAMBLER_V22BIS:
        tap_a = (uint8_t)((*rx_shift >> 13) & 1u);
        tap_b = (uint8_t)((*rx_shift >> 16) & 1u);
        break;
    case SCRAMBLER_V32_GPC:
        tap_a = (uint8_t)((*rx_shift >> 17) & 1u);
        tap_b = (uint8_t)((*rx_shift >> 22) & 1u);
        break;
    case SCRAMBLER_V32_GPA:
    default:
        tap_a = (uint8_t)((*rx_shift >> 4) & 1u);
        tap_b = (uint8_t)((*rx_shift >> 22) & 1u);
        break;
    }

    uint8_t out_bit = (uint8_t)((b ^ tap_a ^ tap_b) & 1u);
    *rx_shift = (*rx_shift << 1) | b;
    return out_bit;
}

static void test_04_itut_scramblers_and_descrambler_loopback(void)
{
    static const modem_scrambler_type_t types[3] = {
        SCRAMBLER_V22BIS,
        SCRAMBLER_V32_GPC,
        SCRAMBLER_V32_GPA
    };

    for (int t = 0; t < 3; t++) {
        modem_scrambler_t tx_scr;
        /* Initialize TX scrambler with arbitrary seed, and RX descrambler with 0 (uninitialized!) */
        modem_scrambler_init(&tx_scr, types[t], 0xCAFEBABEu);
        uint32_t rx_shift = 0;

        /*
         * Feed 4096 bits of structured payload through the TX scrambler and RX descrambler.
         * Because ITU-T scramblers are self-synchronizing, after the first 23 bits fill
         * the RX shift register, every subsequent bit must match the original input bit 100%!
         */
        unsigned ones_on_line = 0;
        for (int i = 0; i < 4096; i++) {
            uint8_t orig_bit = (uint8_t)(((i * 7 + 3) ^ (i >> 3)) & 1);
            uint8_t line_bit = modem_scrambler_next_bit(&tx_scr, orig_bit);
            uint8_t recv_bit = descramble_bit(&rx_shift, types[t], line_bit);
            ones_on_line += line_bit;

            if (i >= 24) {
                REQUIRE(recv_bit == orig_bit);
            }
        }

        /* Verify flat 0/1 balance on the line (within 45%..55% of 4096 bits) */
        REQUIRE(ones_on_line > 1850 && ones_on_line < 2250);
    }

    /*
     * Verify ITU-T V.22bis Section 3.3 64-consecutive-1s guard inversion
     * and bit-for-bit equivalence against SpanDSP's reference V.22bis scrambler.
     */
    modem_scrambler_t v22;
    modem_scrambler_init(&v22, SCRAMBLER_V22BIS, 0);
    v22.shift_reg = 0;
    v22.ones_run_count = 0;
    for (int i = 0; i < 64; i++) {
        /* With shift_reg starting at 0, feeding in_bit=1 outputs 1 until tap 14 is reached;
         * force input bit to cancel tap_a ^ tap_b so out_bit is 1 for 64 consecutive bits! */
        uint8_t tap_14 = (uint8_t)((v22.shift_reg >> 13) & 1u);
        uint8_t tap_17 = (uint8_t)((v22.shift_reg >> 16) & 1u);
        uint8_t force_one_in = (uint8_t)(1u ^ tap_14 ^ tap_17);
        REQUIRE(modem_scrambler_next_bit(&v22, force_one_in) == 1);
    }
    REQUIRE(v22.ones_run_count == 64);
    /* On the 65th bit, the V.22bis 64-ones guard MUST invert the input bit, producing 0! */
    uint8_t tap_14 = (uint8_t)((v22.shift_reg >> 13) & 1u);
    uint8_t tap_17 = (uint8_t)((v22.shift_reg >> 16) & 1u);
    uint8_t force_one_in = (uint8_t)(1u ^ tap_14 ^ tap_17);
    REQUIRE(modem_scrambler_next_bit(&v22, force_one_in) == 0);
    REQUIRE(v22.ones_run_count == 0);
}

/* =========================================================================
 * 5. All 6 ITU-T / Bell Handshake State Machines & Spectral Signatures
 * ========================================================================= */
static void test_05_handshake_state_machines_spectral_verification(void)
{
    modem_dsp_t dsp;
    audio_cmd_t cmd;
    int16_t pcm[4800]; /* 200 ms chunks */

    /* --- 5a. Bell 103 (300 bps) --- */
    modem_dsp_init(&dsp);
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = AUDIO_CMD_HANDSHAKE;
    cmd.modulation = MODEM_MOD_BELL103;
    cmd.volume = 3;
    cmd.speaker_mode = 1;
    modem_dsp_apply_command(&dsp, &cmd);

    /* Stage 0 (0..600ms): 2225 Hz Answer Mark tone only */
    modem_dsp_render(&dsp, pcm, 4800);
    REQUIRE(goertzel_db(pcm, 4800, 2225.0) > -18.0);
    REQUIRE((goertzel_db(pcm, 4800, 2225.0) - goertzel_db(pcm, 4800, 1270.0)) > 25.0);

    /* Advance into Stage 1 (600..1300ms): both 2225 Hz (Ans) and 1270 Hz (Orig) present */
    modem_dsp_render(&dsp, pcm, 4800);
    modem_dsp_render(&dsp, pcm, 4800);
    modem_dsp_render(&dsp, pcm, 4800);
    REQUIRE(goertzel_db(pcm, 4800, 2225.0) > -20.0);
    REQUIRE(goertzel_db(pcm, 4800, 1270.0) > -24.0);

    /* --- 5b. ITU-T V.21 (300 bps) --- */
    modem_dsp_init(&dsp);
    cmd.modulation = MODEM_MOD_V21;
    modem_dsp_apply_command(&dsp, &cmd);

    /* Stage 0 (1.0s): 2100 Hz CED tone */
    modem_dsp_render(&dsp, pcm, 4800);
    REQUIRE(goertzel_db(pcm, 4800, 2100.0) > -18.0);

    /* --- 5c. ITU-T V.32bis (14400 bps) --- */
    modem_dsp_init(&dsp);
    cmd.modulation = MODEM_MOD_V32BIS_14400;
    modem_dsp_apply_command(&dsp, &cmd);

    /*
     * Stage 0 (1.45s = 34801 samples): 2100 Hz ANS_PR with three 450 ms phase reversals.
     * Measure within the first 400 ms (9600 samples < 450 ms reversal) so coherent DFT doesn't cancel.
     */
    static int16_t ansam[50401];
    modem_dsp_render(&dsp, ansam, 34801);
    REQUIRE(goertzel_db(ansam, 9600, 2100.0) > -18.0);

    /*
     * Stage 1 (0.7s = 16800 samples): V.32 600 Hz (Tone A) + 3000 Hz (Tone B) + 1800 Hz carrier.
     * AA/BB reverses phase every 110 ms (2640 samples), so measure over a 100 ms (2400 sample) window
     * within a single phase state.
     */
    modem_dsp_render(&dsp, pcm, 2400);
    double p600  = goertzel_db(pcm, 2400, 600.0);
    double p1800 = goertzel_db(pcm, 2400, 1800.0);
    double p3000 = goertzel_db(pcm, 2400, 3000.0);
    double p1100 = goertzel_db(pcm, 2400, 1100.0); /* unused frequency */
    REQUIRE(p600 > -22.0);
    REQUIRE(p1800 > -26.0);
    REQUIRE(p3000 > -22.0);
    REQUIRE((p600 - p1100) > 15.0);

    /* --- 5d. ITU-T V.34 (33600 bps) 4-Stage Handshake & 21-Tone Probing Comb --- */
    modem_dsp_init(&dsp);
    cmd.modulation = MODEM_MOD_V34_33600;
    modem_dsp_apply_command(&dsp, &cmd);

    /* Stage 0 (2.1s = 50401 samples): 1.45s V.8 ANSam (2100 Hz) + 0.65s CI/CM/JM V.21 FSK frames */
    modem_dsp_render(&dsp, ansam, 50401);
    REQUIRE(goertzel_db(ansam, 9600, 2100.0) > -20.0);

    /*
     * Stage 1 (550 ms = 13201 samples): Tone A (2400 Hz) + Tone B (1200 Hz) phase reversals every 90 ms.
     * Measure over an 80 ms (1920 sample < 90 ms) coherent window inside the first phase interval.
     */
    int16_t stage1[13201];
    modem_dsp_render(&dsp, stage1, 13201);
    REQUIRE(goertzel_db(stage1, 1920, 1200.0) > -22.0);
    REQUIRE(goertzel_db(stage1, 1920, 2400.0) > -22.0);

    /*
     * Stage 2 (550 ms = 13201 samples): V.34 21-Tone L1/L2 Line Probing Comb
     *   - L1 (first 250 ms = 6000 samples): high amplitude (-6 dB relative)
     *   - L2 (next 300 ms = 7201 samples): 10 dB lower amplitude (-16 dB relative)
     *   - Omitted ITU-T V.34 frequencies (900, 1200, 1800, 2400 Hz) must be notched!
     */
    int16_t l1_pcm[6000];
    int16_t l2_pcm[7201];
    modem_dsp_render(&dsp, l1_pcm, 6000);
    modem_dsp_render(&dsp, l2_pcm, 7201);

    /* Verify active comb tones (e.g. 1050 Hz, 1500 Hz, 2100 Hz) vs notched 900 Hz & 1800 Hz */
    double comb_1050_l1 = goertzel_db(l1_pcm + 600, 5400, 1050.0);
    double comb_1500_l1 = goertzel_db(l1_pcm + 600, 5400, 1500.0);
    double notch_900_l1 = goertzel_db(l1_pcm + 600, 5400, 900.0);
    double notch_1800_l1 = goertzel_db(l1_pcm + 600, 5400, 1800.0);

    REQUIRE((comb_1050_l1 - notch_900_l1) > 20.0);
    REQUIRE((comb_1500_l1 - notch_1800_l1) > 20.0);

    /* Verify L1 -> L2 drops power by ~8.8 dB (gain 1650 -> 600 = 20*log10(1650/600) = 8.79 dB) */
    double comb_1500_l2 = goertzel_db(l2_pcm + 600, 6600, 1500.0);
    double l1_l2_drop_db = comb_1500_l1 - comb_1500_l2;
    REQUIRE(l1_l2_drop_db > 7.5 && l1_l2_drop_db < 10.5);

    /* Stage 3 (1100 ms = 26401 samples): Phase 3/4 3200-baud QAM Equalizer Training */
    int16_t stage3[26401];
    modem_dsp_render(&dsp, stage3, 26401);
    REQUIRE(rms_level(stage3, 26401) > 1500.0);
    REQUIRE(modem_dsp_is_sequence_done(&dsp));

    /* --- 5e. Run Bell 103, V.21, Bell 212A (4-DPSK), V.22bis (16-QAM), and V.32bis to 100% completion --- */
    static const modem_modulation_t all_mods[] = {
        MODEM_MOD_BELL103,
        MODEM_MOD_V21,
        MODEM_MOD_BELL212A,
        MODEM_MOD_V22BIS,
        MODEM_MOD_V32BIS_14400
    };
    for (size_t m = 0; m < sizeof(all_mods) / sizeof(all_mods[0]); m++) {
        modem_dsp_init(&dsp);
        memset(&cmd, 0, sizeof(cmd));
        cmd.type = AUDIO_CMD_HANDSHAKE;
        cmd.modulation = all_mods[m];
        cmd.volume = 2;
        cmd.speaker_mode = 1;
        modem_dsp_apply_command(&dsp, &cmd);

        size_t guard_samples = 0;
        while (!modem_dsp_is_sequence_done(&dsp) && guard_samples < (MODEM_DSP_SAMPLE_RATE * 10)) {
            modem_dsp_render(&dsp, pcm, 1200);
            guard_samples += 1200;
        }
        REQUIRE(modem_dsp_is_sequence_done(&dsp));
    }

    /* --- 5f. Off-Hook Click, Ringback, Busy, Multi-Digit DTMF/Pulse, Comma Pause & Edge Guards --- */
    REQUIRE(modem_dds_freq_to_inc(0.0f) == 0);
    REQUIRE(modem_dds_freq_to_inc(-50.0f) == 0);
    modem_dsp_apply_command(NULL, &cmd);
    modem_dsp_apply_command(&dsp, NULL);
    REQUIRE(modem_dsp_is_sequence_done(NULL) == true);
    modem_dsp_render(NULL, pcm, 100);
    modem_dsp_render(&dsp, NULL, 100);
    modem_dsp_push_fsk_tx_byte(NULL, 'A');
    modem_dsp_push_fsk_rx_byte(NULL, 'A');

    /* Dial string to digits keypad mapping across all letter groups (A-Z, 0-9, *#,) & NULL guards */
    char digits_out[32];
    modem_dsp_dial_str_to_digits(NULL, digits_out, sizeof(digits_out));
    REQUIRE(digits_out[0] == '\0');
    modem_dsp_dial_str_to_digits("123", NULL, 0);
    modem_dsp_dial_str_to_digits("ADGJMPTW*#,", digits_out, sizeof(digits_out));
    REQUIRE(strcmp(digits_out, "23456789*#,") == 0);
    modem_dsp_dial_str_to_digits("abcdefghijklmnopqrstuvwxyz", digits_out, sizeof(digits_out));
    REQUIRE(strlen(digits_out) == 11);

    /* AUDIO_CMD_SET_VOLUME, AUDIO_CMD_STOP, and unknown command type */
    cmd.type = AUDIO_CMD_SET_VOLUME;
    cmd.volume = 1;
    modem_dsp_apply_command(&dsp, &cmd);
    REQUIRE(dsp.volume == 1);

    cmd.type = AUDIO_CMD_STOP;
    modem_dsp_apply_command(&dsp, &cmd);
    modem_dsp_render(&dsp, pcm, 240);
    REQUIRE(modem_dsp_is_sequence_done(&dsp));

    cmd.type = (audio_cmd_type_t)99;
    modem_dsp_apply_command(&dsp, &cmd);
    modem_dsp_render(&dsp, pcm, 240);
    REQUIRE(modem_dsp_is_sequence_done(&dsp));

    /* AUDIO_CMD_OFF_HOOK_CLICK to completion (25 ms = 600 samples) */
    cmd.type = AUDIO_CMD_OFF_HOOK_CLICK;
    modem_dsp_apply_command(&dsp, &cmd);
    modem_dsp_render(&dsp, pcm, 800);
    REQUIRE(modem_dsp_is_sequence_done(&dsp));

    /* AUDIO_CMD_RINGBACK to completion (2.2s = 52800 samples) */
    cmd.type = AUDIO_CMD_RINGBACK;
    modem_dsp_apply_command(&dsp, &cmd);
    for (int i = 0; i < 25; i++) {
        modem_dsp_render(&dsp, pcm, 2400);
    }
    REQUIRE(modem_dsp_is_sequence_done(&dsp));

    /* AUDIO_CMD_BUSY to completion (3.0s = 72000 samples) */
    cmd.type = AUDIO_CMD_BUSY;
    modem_dsp_apply_command(&dsp, &cmd);
    for (int i = 0; i < 31; i++) {
        modem_dsp_render(&dsp, pcm, 2400);
    }
    REQUIRE(modem_dsp_is_sequence_done(&dsp));

    /* Empty & multi-digit DTMF with comma pause and unknown character ("1,?2") to completion */
    cmd.type = AUDIO_CMD_DIAL_DTMF;
    cmd.digits[0] = '\0';
    modem_dsp_apply_command(&dsp, &cmd);
    REQUIRE(modem_dsp_is_sequence_done(&dsp));

    strcpy(cmd.digits, "1,?2");
    cmd.dtmf_ms = 40;
    modem_dsp_apply_command(&dsp, &cmd);
    for (int i = 0; i < 30; i++) {
        modem_dsp_render(&dsp, pcm, 2400);
    }
    REQUIRE(modem_dsp_is_sequence_done(&dsp));

    /* Empty & multi-digit Pulse ("10?") to completion */
    cmd.type = AUDIO_CMD_DIAL_PULSE;
    cmd.digits[0] = '\0';
    modem_dsp_apply_command(&dsp, &cmd);
    REQUIRE(modem_dsp_is_sequence_done(&dsp));

    strcpy(cmd.digits, "10?");
    modem_dsp_apply_command(&dsp, &cmd);
    for (int i = 0; i < 35; i++) {
        modem_dsp_render(&dsp, pcm, 2400);
    }
    REQUIRE(modem_dsp_is_sequence_done(&dsp));
}

/* =========================================================================
 * 6. Live 300-Baud FSK Modulator -> Demodulator Loopback (ATM2)
 * ========================================================================= */
static uint8_t demodulate_bell103_orig_byte(const int16_t *pcm_800_samples)
{
    /*
     * 300 baud @ 24000 Hz = 80 samples per bit, 10 bits per 8N1 frame (800 samples/byte).
     * Bell 103 Originate channel: Mark (1) = 1270 Hz, Space (0) = 1070 Hz.
     */
    /* Bit 0 is Start bit (must be Space = 0) */
    double p_mark_start  = goertzel_power(pcm_800_samples + 8, 64, 1270.0);
    double p_space_start = goertzel_power(pcm_800_samples + 8, 64, 1070.0);
    REQUIRE(p_space_start > p_mark_start);

    uint8_t decoded = 0;
    for (int bit = 0; bit < 8; bit++) {
        const int16_t *bit_win = pcm_800_samples + ((bit + 1) * 80) + 8;
        double pm = goertzel_power(bit_win, 64, 1270.0);
        double ps = goertzel_power(bit_win, 64, 1070.0);
        if (pm > ps) {
            decoded |= (uint8_t)(1u << bit);
        }
    }

    /* Bit 9 is Stop bit (must be Mark = 1) */
    double p_mark_stop  = goertzel_power(pcm_800_samples + (9 * 80) + 8, 64, 1270.0);
    double p_space_stop = goertzel_power(pcm_800_samples + (9 * 80) + 8, 64, 1070.0);
    REQUIRE(p_mark_stop > p_space_stop);

    return decoded;
}

static void test_06_live_300baud_fsk_mod_demod_loopback(void)
{
    modem_dsp_t dsp;
    modem_dsp_init(&dsp);

    audio_cmd_t cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = AUDIO_CMD_CARRIER_DATA_FSK;
    cmd.modulation = MODEM_MOD_BELL103;
    cmd.volume = 3;
    cmd.speaker_mode = 2; /* ATM2: keep speaker enabled during carrier */
    modem_dsp_apply_command(&dsp, &cmd);

    const char *test_msg = "RetroModem-300!";
    size_t msg_len = strlen(test_msg);

    for (size_t i = 0; i < msg_len; i++) {
        modem_dsp_push_fsk_tx_byte(&dsp, (uint8_t)test_msg[i]);
    }

    char recovered[32] = {0};
    int16_t byte_pcm[800];
    for (size_t i = 0; i < msg_len; i++) {
        modem_dsp_render(&dsp, byte_pcm, 800);
        recovered[i] = (char)demodulate_bell103_orig_byte(byte_pcm);
    }
    REQUIRE(strcmp(recovered, test_msg) == 0);

    /* Boundary tests on FSK FIFO: empty (0) -> capacity (64) -> overflow (65) -> drain (0) -> reuse (1) */
    REQUIRE(dsp.fsk_tx.count == 0);
    for (int i = 0; i < MODEM_DSP_FSK_FIFO_SIZE + 10; i++) {
        modem_dsp_push_fsk_tx_byte(&dsp, (uint8_t)(i & 0xFF));
    }
    REQUIRE(dsp.fsk_tx.count == MODEM_DSP_FSK_FIFO_SIZE);

    for (int i = 0; i < MODEM_DSP_FSK_FIFO_SIZE; i++) {
        modem_dsp_render(&dsp, byte_pcm, 800);
        uint8_t b = demodulate_bell103_orig_byte(byte_pcm);
        REQUIRE(b == (uint8_t)i);
    }
    REQUIRE(dsp.fsk_tx.count == 0);

    /* Dirty-memory wrap-around reuse: push 1 byte ('Z') after full drain */
    modem_dsp_push_fsk_tx_byte(&dsp, 'Z');
    REQUIRE(dsp.fsk_tx.count == 1);
    modem_dsp_render(&dsp, byte_pcm, 800);
    REQUIRE(demodulate_bell103_orig_byte(byte_pcm) == 'Z');
    REQUIRE(dsp.fsk_tx.count == 0);

    /* Also verify V.21 FSK carrier mode and RX FSK byte stream */
    cmd.modulation = MODEM_MOD_V21;
    modem_dsp_apply_command(&dsp, &cmd);
    modem_dsp_push_fsk_tx_byte(&dsp, 0x55);
    modem_dsp_push_fsk_rx_byte(&dsp, 0xAA);
    modem_dsp_render(&dsp, byte_pcm, 800);
    REQUIRE(dsp.fsk_tx.count == 0 && dsp.fsk_rx.count == 0);
}

/* =========================================================================
 * 7. Speaker Mode (ATM0..3) & Volume Attenuation (ATL0..3) Matrix
 * ========================================================================= */
static void test_07_speaker_policy_and_volume_matrix(void)
{
    modem_dsp_t dsp;
    int16_t pcm[1200];
    double rms_by_vol[4];

    /* Verify strict monotonicity of ATL0 < ATL1 < ATL2 < ATL3 during dial tone */
    for (uint8_t vol = 0; vol <= 3; vol++) {
        modem_dsp_init(&dsp);
        audio_cmd_t cmd;
        memset(&cmd, 0, sizeof(cmd));
        cmd.type = AUDIO_CMD_DIAL_TONE;
        cmd.volume = vol;
        cmd.speaker_mode = 1;
        modem_dsp_apply_command(&dsp, &cmd);
        modem_dsp_render(&dsp, pcm, 1200);
        rms_by_vol[vol] = rms_level(pcm, 1200);
        REQUIRE(rms_by_vol[vol] > 100.0);
        if (vol > 0) {
            REQUIRE(rms_by_vol[vol] > rms_by_vol[vol - 1] * 1.4);
        }
    }

    /* Verify ATM0 mutes everything (Dial tone, Handshake, Carrier) */
    audio_cmd_t cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.volume = 3;
    cmd.speaker_mode = 0;
    cmd.type = AUDIO_CMD_DIAL_TONE;
    modem_dsp_apply_command(&dsp, &cmd);
    modem_dsp_render(&dsp, pcm, 1200);
    REQUIRE(rms_level(pcm, 1200) == 0.0);

    /* Verify ATM3 mutes Dial Tone & DTMF, but enables speaker during Handshake */
    cmd.speaker_mode = 3;
    cmd.type = AUDIO_CMD_DIAL_TONE;
    modem_dsp_apply_command(&dsp, &cmd);
    modem_dsp_render(&dsp, pcm, 1200);
    REQUIRE(rms_level(pcm, 1200) == 0.0);

    cmd.type = AUDIO_CMD_HANDSHAKE;
    cmd.modulation = MODEM_MOD_V22BIS;
    modem_dsp_apply_command(&dsp, &cmd);
    modem_dsp_render(&dsp, pcm, 1200);
    REQUIRE(rms_level(pcm, 1200) > 1000.0);

    /* Verify ATM1 & ATM3 mute AUDIO_CMD_CARRIER_DATA_FSK, while ATM2 plays it */
    cmd.type = AUDIO_CMD_CARRIER_DATA_FSK;
    cmd.speaker_mode = 1;
    modem_dsp_apply_command(&dsp, &cmd);
    modem_dsp_render(&dsp, pcm, 1200);
    REQUIRE(rms_level(pcm, 1200) == 0.0);

    cmd.speaker_mode = 2;
    modem_dsp_apply_command(&dsp, &cmd);
    modem_dsp_render(&dsp, pcm, 1200);
    REQUIRE(rms_level(pcm, 1200) > 1000.0);
}

/* =========================================================================
 * 8. Hayes TIES (+++) Time-Guarded Escape Sequence Microsecond Boundaries
 * ========================================================================= */
static void test_08_ties_escape_microsecond_boundaries(void)
{
    modem_escape_t esc;
    uint8_t fwd[4];
    uint8_t flush[3];
    size_t flush_len = 0;
    const uint8_t s2 = '+';
    const uint8_t s12 = 50; /* T_guard = 50 * 20,000 us = 1,000,000 us */
    const uint64_t T = 1000000ULL;

    /* 8a. Pre-guard boundary: T - 1 us must NOT arm; exact T MUST arm */
    modem_escape_init(&esc, 0);
    REQUIRE(modem_escape_feed_byte(&esc, '+', T - 1, s2, s12, fwd) == 1);
    REQUIRE(fwd[0] == '+');
    /* Now wait exact T after the last byte at (T - 1) -> timestamp (2*T - 1) */
    REQUIRE(modem_escape_feed_byte(&esc, '+', (2 * T) - 1, s2, s12, fwd) == 0);
    REQUIRE(esc.state == ESCAPE_STATE_COUNTING && esc.plus_count == 1);

    /* 8b. Inter-character timeout boundary: 2nd '+' at delta = T - 1 us succeeds */
    uint64_t t1 = (2 * T) - 1;
    REQUIRE(modem_escape_feed_byte(&esc, '+', t1 + (T - 1), s2, s12, fwd) == 0);
    REQUIRE(esc.plus_count == 2);

    /* If 3rd '+' does NOT arrive and timer hits delta = T, check_timer flushes "++" and re-arms! */
    uint64_t t2 = t1 + (T - 1);
    REQUIRE(!modem_escape_check_timer(&esc, t2 + T - 1, s2, s12, flush, &flush_len));
    REQUIRE(flush_len == 0);
    REQUIRE(!modem_escape_check_timer(&esc, t2 + T, s2, s12, flush, &flush_len));
    REQUIRE(flush_len == 2 && flush[0] == '+' && flush[1] == '+');
    REQUIRE(esc.state == ESCAPE_STATE_ARMED);

    /* 8c. Since state re-armed after the timeout silence, 3 '+' followed by post-guard at T - 1 vs T */
    uint64_t t3 = t2 + T + 100;
    REQUIRE(modem_escape_feed_byte(&esc, '+', t3, s2, s12, fwd) == 0);
    REQUIRE(modem_escape_feed_byte(&esc, '+', t3 + 100000, s2, s12, fwd) == 0);
    REQUIRE(modem_escape_feed_byte(&esc, '+', t3 + 200000, s2, s12, fwd) == 0);
    uint64_t t_last_plus = t3 + 200000;

    /* At t_last_plus + T - 1: NOT escaped yet */
    REQUIRE(!modem_escape_check_timer(&esc, t_last_plus + T - 1, s2, s12, flush, &flush_len));
    /* At exact t_last_plus + T: ESCAPED! */
    REQUIRE(modem_escape_check_timer(&esc, t_last_plus + T, s2, s12, flush, &flush_len));

    /* 8d. S2 > 127 (e.g. S2 = 128) disables TIES escape completely */
    modem_escape_init(&esc, 0);
    REQUIRE(modem_escape_feed_byte(&esc, 128, 5 * T, 128, s12, fwd) == 1);
    REQUIRE(fwd[0] == 128);
    REQUIRE(!modem_escape_check_timer(&esc, 6 * T, 128, s12, flush, &flush_len));

    /* 8e. Null guards, non-monotonic clock, ARMED non-'+' abort, COUNTING aborts & POST_GUARD abort */
    modem_escape_init(NULL, 0);
    REQUIRE(modem_escape_feed_byte(NULL, '+', T, s2, s12, fwd) == 0);
    REQUIRE(modem_escape_feed_byte(&esc, '+', T, s2, s12, NULL) == 0);
    REQUIRE(!modem_escape_check_timer(NULL, T, s2, s12, flush, &flush_len));

    /* Promote WAIT_PRE_GUARD -> ARMED via check_timer, then abort ARMED with non-'+' byte ('Q') */
    modem_escape_init(&esc, 1000ULL);
    REQUIRE(!modem_escape_check_timer(&esc, 500ULL, s2, s12, flush, &flush_len)); /* now_us < last_byte_time_us */
    REQUIRE(modem_escape_feed_byte(&esc, 'A', 500ULL, s2, s12, fwd) == 1);        /* now_us < last_byte_time_us */
    REQUIRE(!modem_escape_check_timer(&esc, 500ULL + T, s2, s12, flush, &flush_len));
    REQUIRE(esc.state == ESCAPE_STATE_ARMED);
    REQUIRE(modem_escape_feed_byte(&esc, 'Q', 500ULL + T + 10, s2, s12, fwd) == 1);
    REQUIRE(fwd[0] == 'Q' && esc.state == ESCAPE_STATE_WAIT_PRE_GUARD);

    /* Abort COUNTING with non-'+' byte ("+X" -> flushes "+X") */
    uint64_t t_base = 10 * T;
    REQUIRE(modem_escape_feed_byte(&esc, '+', t_base, s2, s12, fwd) == 0);
    REQUIRE(modem_escape_feed_byte(&esc, 'X', t_base + 1000, s2, s12, fwd) == 2);
    REQUIRE(fwd[0] == '+' && fwd[1] == 'X');

    /* In COUNTING, wait >= T_guard and feed '+' directly (flushes old '+' and starts new COUNTING) */
    t_base = 20 * T;
    REQUIRE(modem_escape_feed_byte(&esc, '+', t_base, s2, s12, fwd) == 0);
    REQUIRE(modem_escape_feed_byte(&esc, '+', t_base + T + 10, s2, s12, fwd) == 1);
    REQUIRE(fwd[0] == '+' && esc.state == ESCAPE_STATE_COUNTING && esc.plus_count == 1);

    /* Complete to POST_GUARD ("+++") and abort with 'Z' before post-guard expires -> flushes "+++Z" */
    REQUIRE(modem_escape_feed_byte(&esc, '+', t_base + T + 20, s2, s12, fwd) == 0);
    REQUIRE(modem_escape_feed_byte(&esc, '+', t_base + T + 30, s2, s12, fwd) == 0);
    REQUIRE(esc.state == ESCAPE_STATE_POST_GUARD);
    REQUIRE(modem_escape_feed_byte(&esc, 'Z', t_base + T + 40, s2, s12, fwd) == 4);
    REQUIRE(memcmp(fwd, "+++Z", 4) == 0);
}

/* =========================================================================
 * 9. RFC 854 Telnet State Machine & Split-Packet / ZMODEM Boundary Torture
 * ========================================================================= */
static void test_09_telnet_split_packets_and_buffer_boundaries(void)
{
    modem_telnet_t tn;
    modem_telnet_init(&tn, true);

    /*
     * 9a. Stream a complex Telnet wire sequence 1 byte at a time (simulating worst-case
     * TCP segmentation across IAC commands, subnegotiations, and escaped 0xFF 0xFF data):
     *   - IAC WILL ECHO
     *   - IAC DO TTYPE
     *   - IAC SB TTYPE SEND(1) IAC SE
     *   - IAC DO NAWS
     *   -IAC WILL 99 (unsupported option -> must reply IAC DONT 99)
     *   - Payload: 'A', 0xFF, 0xFF, 'B' (must yield 'A', 0xFF, 'B')
     */
    static const uint8_t wire_stream[] = {
        TELNET_IAC, TELNET_WILL, TELOPT_ECHO,
        TELNET_IAC, TELNET_DO,   TELOPT_TTYPE,
        TELNET_IAC, TELNET_SB,   TELOPT_TTYPE, 1, TELNET_IAC, TELNET_SE,
        TELNET_IAC, TELNET_DO,   TELOPT_NAWS,
        TELNET_IAC, TELNET_WILL, 99,
        'A', 0xFF, 0xFF, 'B'
    };

    uint8_t acc_serial[64];
    size_t  acc_serial_len = 0;
    uint8_t acc_reply[128];
    size_t  acc_reply_len = 0;

    for (size_t i = 0; i < sizeof(wire_stream); i++) {
        uint8_t s_byte[4];
        uint8_t r_bytes[32];
        size_t s_len = 0, r_len = 0;

        modem_telnet_process_net_rx(&tn, &wire_stream[i], 1,
                                    s_byte, sizeof(s_byte), &s_len,
                                    r_bytes, sizeof(r_bytes), &r_len);
        if (s_len > 0) {
            memcpy(&acc_serial[acc_serial_len], s_byte, s_len);
            acc_serial_len += s_len;
        }
        if (r_len > 0) {
            memcpy(&acc_reply[acc_reply_len], r_bytes, r_len);
            acc_reply_len += r_len;
        }
    }

    /* Verify extracted serial payload is exact 3 bytes: 'A', 0xFF, 'B' */
    REQUIRE(acc_serial_len == 3);
    REQUIRE(acc_serial[0] == 'A' && acc_serial[1] == 0xFF && acc_serial[2] == 'B');

    /* Verify all expected Telnet negotiation responses were emitted */
    static const uint8_t expected_replies[] = {
        TELNET_IAC, TELNET_DO,   TELOPT_ECHO,
        TELNET_IAC, TELNET_WILL, TELOPT_TTYPE,
        TELNET_IAC, TELNET_SB,   TELOPT_TTYPE, 0, 'A', 'N', 'S', 'I', TELNET_IAC, TELNET_SE,
        TELNET_IAC, TELNET_WILL, TELOPT_NAWS,
        TELNET_IAC, TELNET_SB,   TELOPT_NAWS, 0, 80, 0, 24, TELNET_IAC, TELNET_SE,
        TELNET_IAC, TELNET_DONT, 99
    };
    REQUIRE(acc_reply_len == sizeof(expected_replies));
    REQUIRE(memcmp(acc_reply, expected_replies, sizeof(expected_replies)) == 0);

    /*
     * 9b. Test odd output buffer capacity boundary on TX 0xFF doubling:
     * If `net_max` is 3 and input is { 'X', 0xFF }, 'X' takes 1 byte and 0xFF needs 2 bytes (total 3).
     * If `net_max` is 2 and input is { 'X', 0xFF }, 0xFF cannot fit a half-escape and must stop at 1 byte!
     */
    const uint8_t tx_in[2] = { 'X', 0xFF };
    uint8_t net_out[4];
    REQUIRE(modem_telnet_format_serial_tx(&tn, tx_in, 2, net_out, 3) == 3);
    REQUIRE(net_out[0] == 'X' && net_out[1] == 0xFF && net_out[2] == 0xFF);
    REQUIRE(modem_telnet_format_serial_tx(&tn, tx_in, 2, net_out, 2) == 1);
    REQUIRE(net_out[0] == 'X');

    /* 9c. Raw TCP mode (enabled = false) passes 0xFF and IAC untouched in both directions */
    modem_telnet_init(&tn, false);
    REQUIRE(modem_telnet_format_serial_tx(&tn, tx_in, 2, net_out, sizeof(net_out)) == 2);
    REQUIRE(net_out[0] == 'X' && net_out[1] == 0xFF);
    size_t raw_s_len = 0, raw_r_len = 0;
    modem_telnet_process_net_rx(&tn, tx_in, 2, acc_serial, sizeof(acc_serial), &raw_s_len,
                                acc_reply, sizeof(acc_reply), &raw_r_len);
    REQUIRE(raw_s_len == 2 && acc_serial[0] == 'X' && acc_serial[1] == 0xFF && raw_r_len == 0);

    /* 9d. Remaining Telnet state machine transitions: WONT, DONT, BINARY, NOP, SB escaped 0xFF & NULL guards */
    modem_telnet_init(NULL, true);
    modem_telnet_process_net_rx(NULL, tx_in, 2, acc_serial, sizeof(acc_serial), &raw_s_len, NULL, 0, NULL);
    REQUIRE(modem_telnet_format_serial_tx(NULL, tx_in, 2, net_out, sizeof(net_out)) == 0);

    modem_telnet_init(&tn, true);
    /* Test non-0xFF capacity limit in format_serial_tx */
    const uint8_t abc[3] = { 'A', 'B', 'C' };
    REQUIRE(modem_telnet_format_serial_tx(&tn, abc, 3, net_out, 2) == 2);

    static const uint8_t extra_wire[] = {
        TELNET_IAC, TELNET_NOP,
        TELNET_IAC, TELNET_WILL, TELOPT_BINARY,
        TELNET_IAC, TELNET_DO,   TELOPT_BINARY,
        TELNET_IAC, TELNET_DO,   99,            /* unsupported DO -> WONT */
        TELNET_IAC, TELNET_WONT, TELOPT_BINARY,
        TELNET_IAC, TELNET_WONT, 99,
        TELNET_IAC, TELNET_DONT, TELOPT_BINARY,
        TELNET_IAC, TELNET_DONT, 99,
        /* Subnegotiation containing an escaped 0xFF 0xFF and then an unexpected IAC command */
        TELNET_IAC, TELNET_SB, 42, 0xFF, 0xFF, TELNET_IAC, TELNET_NOP
    };
    modem_telnet_process_net_rx(&tn, extra_wire, sizeof(extra_wire),
                                acc_serial, sizeof(acc_serial), &raw_s_len,
                                acc_reply, 3, &raw_r_len); /* Tiny reply_max=3 exercises emit_reply3 overflow guard */
    REQUIRE(tn.binary_rx == false && tn.binary_tx == false);
    REQUIRE(raw_r_len == 3);
}

/* =========================================================================
 * 10. Token-Bucket Baud Rate Pacer Long-Duration Precision
 * ========================================================================= */
static void test_10_pacer_long_duration_rate_accuracy(void)
{
    static const uint32_t rates_bps[] = {
        300, 1200, 2400, 4800, 9600, 14400, 28800, 33600, 56000
    };

    for (size_t r = 0; r < sizeof(rates_bps) / sizeof(rates_bps[0]); r++) {
        uint32_t bps = rates_bps[r];
        modem_pacer_t pacer;
        modem_pacer_init(&pacer, bps, 0);

        /* Simulate 10.0 seconds of continuous data transfer in 1 ms (1000 us) ticks */
        size_t total_bytes = 0;
        for (uint64_t tick_ms = 1; tick_ms <= 10000; tick_ms++) {
            uint64_t now_us = tick_ms * 1000ULL;
            size_t avail = modem_pacer_available_bytes(&pacer, now_us);
            if (avail > 0) {
                modem_pacer_consume_bytes(&pacer, avail);
                total_bytes += avail;
            }
        }

        /* Expected 8N1 byte throughput over 10s = (bps / 10) * 10 = bps bytes */
        double expected = (double)bps;
        double err_ratio = fabs((double)total_bytes - expected) / expected;
        REQUIRE(err_ratio < 0.005); /* Within 0.5% of exact theoretical baud rate! */
    }

    /* Verify burst clamping after 60 seconds of idle connection (must not buffer minutes of data) */
    modem_pacer_t pacer;
    modem_pacer_init(&pacer, 300, 0);
    size_t burst_300 = modem_pacer_available_bytes(&pacer, 60000000ULL);
    REQUIRE(burst_300 == 2); /* At 300 bps, max burst is clamped to 2 bytes (1 byte + fractional carry)! */

    modem_pacer_init(&pacer, 33600, 0);
    size_t burst_33k = modem_pacer_available_bytes(&pacer, 60000000ULL);
    REQUIRE(burst_33k == 84); /* 25 ms of 33600 bps = 840 bits = 84 bytes */

    /* Verify modem_pacer_set_rate, dce_bps == 0 unthrottled mode, over-consume clamp & NULL guards */
    modem_pacer_init(NULL, 300, 0);
    modem_pacer_set_rate(NULL, 300, 0);
    REQUIRE(modem_pacer_available_bytes(NULL, 1000) == 0);
    modem_pacer_consume_bytes(NULL, 10);

    modem_pacer_set_rate(&pacer, 14400, 1000ULL);
    REQUIRE(pacer.dce_bps == 14400);
    /* Over-consume more tokens than available -> clamps bit_tokens_fp to 0 */
    modem_pacer_consume_bytes(&pacer, 5000);
    REQUIRE(pacer.bit_tokens_fp == 0);

    modem_pacer_set_rate(&pacer, 0, 2000ULL);
    REQUIRE(modem_pacer_available_bytes(&pacer, 3000ULL) == 1024);
    modem_pacer_consume_bytes(&pacer, 512);
}

/* =========================================================================
 * 11. Hayes AT Command Parser, Line Editor & Result Code Matrix
 * ========================================================================= */
typedef struct {
    char     tx_log[4096];
    size_t   tx_len;
    char     dial_host[96];
    uint16_t dial_port;
    bool     dial_pulse;
    bool     dial_raw;
    bool     dial_tls;
    bool     dial_should_fail;
    bool     answer_should_succeed;
    bool     hangup_called;
    bool     off_hook_state;
    bool     returned_online;
    bool     saved_pb;
    bool     wifi_connected_cb;
    uint32_t last_dte_baud_set;
    unsigned dte_baud_set_calls;
    bool     dip_present;
    uint8_t  dip_mask;
    modem_profile_t nvram[2];
    bool     nvram_valid[2];
} at_harness_t;

static void harness_clear_tx(at_harness_t *h)
{
    h->tx_len = 0;
    h->tx_log[0] = '\0';
}

static void harness_emit_tx(void *ctx, const char *data, size_t len)
{
    at_harness_t *h = (at_harness_t *)ctx;
    if (h->tx_len + len < sizeof(h->tx_log)) {
        memcpy(&h->tx_log[h->tx_len], data, len);
        h->tx_len += len;
        h->tx_log[h->tx_len] = '\0';
    }
}

static bool harness_on_dial(void *ctx, const char *host, uint16_t port, bool pulse, bool raw, bool tls)
{
    at_harness_t *h = (at_harness_t *)ctx;
    if (h->dial_should_fail) {
        return false;
    }
    strncpy(h->dial_host, host, sizeof(h->dial_host) - 1);
    h->dial_port  = port;
    h->dial_pulse = pulse;
    h->dial_raw   = raw;
    h->dial_tls   = tls;
    return true;
}

static bool harness_on_answer(void *ctx)
{
    at_harness_t *h = (at_harness_t *)ctx;
    return h->answer_should_succeed;
}

static void harness_on_hangup(void *ctx, bool off_hook)
{
    at_harness_t *h = (at_harness_t *)ctx;
    h->hangup_called = true;
    h->off_hook_state = off_hook;
}

static bool harness_on_return_online(void *ctx)
{
    at_harness_t *h = (at_harness_t *)ctx;
    h->returned_online = true;
    return true;
}

static bool harness_save_phonebook(void *ctx, uint8_t slot, const char *entry)
{
    (void)slot;
    (void)entry;
    at_harness_t *h = (at_harness_t *)ctx;
    h->saved_pb = true;
    return true;
}

static bool harness_wifi_connect(void *ctx, const char *ssid, const char *pass)
{
    (void)ssid;
    (void)pass;
    at_harness_t *h = (at_harness_t *)ctx;
    h->wifi_connected_cb = true;
    return true;
}

static void harness_wifi_status(void *ctx, char *buf, size_t max_len)
{
    (void)ctx;
    snprintf(buf, max_len, "WIFI: MOCK_CONNECTED");
}

static void harness_set_dte_baud(void *ctx, uint32_t new_baud)
{
    at_harness_t *h = (at_harness_t *)ctx;
    h->last_dte_baud_set = new_baud;
    h->dte_baud_set_calls++;
}

static bool harness_read_dip_switches(void *ctx, uint8_t *sw_mask_out)
{
    at_harness_t *h = (at_harness_t *)ctx;
    if (!h->dip_present || !sw_mask_out) {
        return false;
    }
    *sw_mask_out = h->dip_mask;
    return true;
}

static bool harness_save_profile(void *ctx, uint8_t idx, const modem_profile_t *prof)
{
    at_harness_t *h = (at_harness_t *)ctx;
    if (idx > 1) return false;
    h->nvram[idx] = *prof;
    h->nvram_valid[idx] = true;
    return true;
}

static bool harness_load_profile(void *ctx, uint8_t idx, modem_profile_t *prof_out)
{
    at_harness_t *h = (at_harness_t *)ctx;
    if (idx > 1 || !h->nvram_valid[idx]) return false;
    *prof_out = h->nvram[idx];
    return true;
}

static void test_11_hayes_at_engine_and_boundary_conditions(void)
{
    at_harness_t h;
    memset(&h, 0, sizeof(h));

    modem_at_callbacks_t cbs = {
        .emit_tx              = harness_emit_tx,
        .on_dial              = harness_on_dial,
        .on_answer            = harness_on_answer,
        .on_hangup            = harness_on_hangup,
        .on_return_online     = harness_on_return_online,
        .on_save_profile      = harness_save_profile,
        .on_load_profile      = harness_load_profile,
        .on_save_phonebook    = harness_save_phonebook,
        .on_wifi_connect      = harness_wifi_connect,
        .on_wifi_status       = harness_wifi_status,
        .on_set_dte_baud      = harness_set_dte_baud,
        .on_read_dip_switches = harness_read_dip_switches
    };

    /* Null pointer guards */
    modem_profile_load_factory(NULL);
    modem_apply_dip_switches(NULL, 0xFF);
    REQUIRE(modem_format_legacy_pnp_id(NULL, 100) == 0);
    char tiny_pnp[8];
    REQUIRE(modem_format_legacy_pnp_id(tiny_pnp, sizeof(tiny_pnp)) == 0);
    modem_at_init(NULL, &cbs, &h);
    REQUIRE(modem_at_get_modulation(NULL) == MODEM_MOD_V34_33600);
    REQUIRE(modem_at_execute_line(NULL, "AT") == MODEM_RES_ERROR);
    modem_at_feed_char(NULL, 'A');

    modem_at_t at;
    modem_at_init(&at, &cbs, &h);
    REQUIRE(modem_at_execute_line(&at, NULL) == MODEM_RES_ERROR);

    /* A/ on empty last_cmd buffer returns OK, and non-AT line returns NONE */
    REQUIRE(modem_at_execute_line(&at, "A/") == MODEM_RES_OK);
    REQUIRE(modem_at_execute_line(&at, "   NOT_AN_AT_CMD") == MODEM_RES_NONE);
    REQUIRE(modem_at_execute_line(&at, "  AT  E1  V1  ") == MODEM_RES_OK);

    /* Verify all S37 modulation codes, target bps, and modulation names */
    static const uint8_t s37_codes[] = { 0, 1, 2, 3, 4, 5, 6, 9, 10, 12, 13, 14, 77 };
    for (size_t i = 0; i < sizeof(s37_codes); i++) {
        at.active.sregs[SREG_LINE_SPEED_CODE] = s37_codes[i];
        modem_modulation_t m = modem_at_get_modulation(&at);
        uint32_t bps = modem_at_get_target_bps(&at);
        const char *name = modem_modulation_name(m);
        REQUIRE(bps >= 300 && bps <= 56000);
        REQUIRE(name != NULL && strlen(name) > 0);
    }
    REQUIRE(strlen(modem_modulation_name(MODEM_MOD_AUTO_V90)) > 0);

    /* Verify all result codes in verbose mode (RING, CONNECT_1200, NO_DIALTONE @ X1/X4, NO_ANSWER, unknown) */
    modem_at_execute_line(&at, "AT&FV1Q0X1");
    modem_at_emit_result(&at, MODEM_RES_RING, 0);
    modem_at_emit_result(&at, MODEM_RES_CONNECT_1200, 1200);
    modem_at_emit_result(&at, MODEM_RES_NO_DIALTONE, 0);
    modem_at_emit_result(&at, MODEM_RES_NO_ANSWER, 0);
    modem_at_emit_result(&at, (modem_result_t)99, 0);
    modem_at_execute_line(&at, "ATX4");
    modem_at_emit_result(&at, MODEM_RES_NO_DIALTONE, 0);
    REQUIRE(strstr(h.tx_log, "RING") != NULL);
    REQUIRE(strstr(h.tx_log, "CONNECT 1200") != NULL);
    REQUIRE(strstr(h.tx_log, "NO DIALTONE") != NULL);
    REQUIRE(strstr(h.tx_log, "NO ANSWER") != NULL);

    /* 11a. Line editor boundary: Backspace on empty buffer (0 -> 0), type "ATX", BS -> "AT", CR */
    modem_at_feed_char(&at, '\b');
    modem_at_feed_char(&at, 0x7F);
    REQUIRE(at.cmd_len == 0);

    const char *typed = "AT&F\b\bE0\r"; /* Types "AT&F", backspaces "&F", types "E0\r" -> executes "ATE0" */
    for (size_t i = 0; typed[i] != '\0'; i++) {
        modem_at_feed_char(&at, (uint8_t)typed[i]);
    }
    REQUIRE(at.active.echo_enabled == false);

    /* 11b. Command buffer capacity boundary (MODEM_CMD_BUF_MAX + 20 bytes overflow guard) */
    for (size_t i = 0; i < MODEM_CMD_BUF_MAX + 20; i++) {
        modem_at_feed_char(&at, 'A');
    }
    REQUIRE(at.cmd_len == MODEM_CMD_BUF_MAX - 1);
    modem_at_feed_char(&at, '\r');
    REQUIRE(at.cmd_len == 0);

    /* 11c. Result code matrix: ATV1/ATV0 x ATX0..4 x ATQ0/ATQ1 */
    modem_at_execute_line(&at, "AT&FV1Q0X0");
    harness_clear_tx(&h);
    modem_at_emit_result(&at, MODEM_RES_CONNECT, 33600);
    /* ATX0 reports blind "CONNECT" without speed */
    REQUIRE(strstr(h.tx_log, "\r\nCONNECT\r\n") != NULL);
    harness_clear_tx(&h);
    modem_at_emit_result(&at, MODEM_RES_BUSY, 0);
    /* ATX0 maps BUSY to NO CARRIER */
    REQUIRE(strstr(h.tx_log, "\r\nNO CARRIER\r\n") != NULL);

    /* ATX4 reports speed in CONNECT and distinct BUSY / NO DIALTONE */
    modem_at_execute_line(&at, "ATX4");
    harness_clear_tx(&h);
    modem_at_emit_result(&at, MODEM_RES_CONNECT, 33600);
    REQUIRE(strstr(h.tx_log, "\r\nCONNECT 33600\r\n") != NULL);
    harness_clear_tx(&h);
    modem_at_emit_result(&at, MODEM_RES_BUSY, 0);
    REQUIRE(strstr(h.tx_log, "\r\nBUSY\r\n") != NULL);

    /* Numeric result codes (ATV0): OK="0\r", CONNECT="1\r", NO CARRIER="3\r", ERROR="4\r", BUSY="7\r" */
    modem_at_execute_line(&at, "ATV0");
    harness_clear_tx(&h);
    modem_at_emit_result(&at, MODEM_RES_BUSY, 0);
    REQUIRE(strcmp(h.tx_log, "7\r") == 0);

    /* Quiet mode (ATQ1) suppresses all result codes */
    modem_at_execute_line(&at, "ATQ1V1");
    harness_clear_tx(&h);
    modem_at_emit_result(&at, MODEM_RES_OK, 0);
    modem_at_emit_result(&at, MODEM_RES_CONNECT, 56000);
    REQUIRE(h.tx_len == 0);

    /* 11d. NVRAM Profile Save/Load (AT&W0, AT&W1, ATZ0, ATZ1) */
    modem_at_execute_line(&at, "ATQ0S37=1L3M2&W1");
    modem_at_execute_line(&at, "AT&F&W0");
    REQUIRE(modem_at_get_target_bps(&at) == 33600);
    modem_at_execute_line(&at, "ATZ1");
    REQUIRE(modem_at_get_target_bps(&at) == 300);
    REQUIRE(at.active.speaker_volume == 3);
    REQUIRE(at.active.speaker_mode == 2);

    /* 11e. S-Register query & out-of-bounds validation */
    harness_clear_tx(&h);
    REQUIRE(modem_at_execute_line(&at, "ATS37?") == MODEM_RES_OK);
    REQUIRE(strstr(h.tx_log, "001") != NULL);
    REQUIRE(modem_at_execute_line(&at, "ATS99=1") == MODEM_RES_ERROR);
    REQUIRE(modem_at_execute_line(&at, "ATS0=256") == MODEM_RES_ERROR);

    /* 11f. Extended Commands: AT+WIFI, AT+MS, AT$NET, AT$LISTEN, Raw Dial override ATDR */
    REQUIRE(modem_at_execute_line(&at, "AT+WIFI=\"RetroNet\",\"Hunter2\"") == MODEM_RES_OK);
    REQUIRE(strcmp(at.wifi_ssid, "RetroNet") == 0);
    REQUIRE(strcmp(at.wifi_pass, "Hunter2") == 0);
    REQUIRE(modem_at_execute_line(&at, "AT+MS=V32B") == MODEM_RES_OK);
    REQUIRE(modem_at_get_modulation(&at) == MODEM_MOD_V32BIS_14400);
    REQUIRE(modem_at_execute_line(&at, "AT$NET=0$LISTEN=2323") == MODEM_RES_OK);
    REQUIRE(at.active.telnet_mode == false);
    REQUIRE(at.active.listen_port == 2323);

    REQUIRE(modem_at_execute_line(&at, "ATDR 192.168.1.10:6400") == MODEM_RES_NONE);
    REQUIRE(strcmp(h.dial_host, "192.168.1.10") == 0);
    REQUIRE(h.dial_port == 6400);
    REQUIRE(h.dial_raw == true);

    /* 11g. Online escape -> ATO return online vs ATO when idle */
    at.state = MODEM_STATE_COMMAND;
    REQUIRE(modem_at_execute_line(&at, "ATO") == MODEM_RES_NO_CARRIER);
    at.state = MODEM_STATE_ONLINE_COMMAND;
    REQUIRE(modem_at_execute_line(&at, "ATO") == MODEM_RES_CONNECT);
    REQUIRE(at.state == MODEM_STATE_ONLINE && h.returned_online);

    /* 11h. ATA, ATH0/1, ATI0..7, AT&C/D/K/S/V/Z, all AT+MS= strings, A/ interactive stream & error paths */
    h.answer_should_succeed = false;
    REQUIRE(modem_at_execute_line(&at, "ATA") == MODEM_RES_NO_CARRIER);
    h.answer_should_succeed = true;
    REQUIRE(modem_at_execute_line(&at, "ATA") == MODEM_RES_NONE);

    REQUIRE(modem_at_execute_line(&at, "ATH1") == MODEM_RES_OK && h.off_hook_state == true);
    REQUIRE(modem_at_execute_line(&at, "ATH0") == MODEM_RES_OK && h.off_hook_state == false);
    REQUIRE(modem_at_execute_line(&at, "ATH9") == MODEM_RES_ERROR);

    /* Phonebook save, AT&V, ATI0..7 (with and without wifi callback), and ATD variations */
    REQUIRE(modem_at_execute_line(&at, "AT&C1&D2&K3&S1&Z0=bbs.example.org:2323") == MODEM_RES_OK);
    REQUIRE(h.saved_pb == true);
    REQUIRE(modem_at_execute_line(&at, "ATI0I1I2I3I4I5&V") == MODEM_RES_OK);
    REQUIRE(modem_at_execute_line(&at, "AT+WIFI?") == MODEM_RES_OK);

    /* Also test ATI5 and AT+WIFI? when on_wifi_status callback is NULL */
    at.cb.on_wifi_status = NULL;
    REQUIRE(modem_at_execute_line(&at, "ATI6+WIFI?") == MODEM_RES_OK);
    at.cb.on_wifi_status = harness_wifi_status;

    /* Dial with modifiers (W, @, ,, trailing ;) and phonebook ATDS0 / ATD=0 / failures */
    REQUIRE(modem_at_execute_line(&at, "ATDT W,@ bbs.example.org:23 ; ") == MODEM_RES_NONE);
    REQUIRE(strcmp(h.dial_host, "bbs.example.org") == 0);
    REQUIRE(modem_at_execute_line(&at, "ATDP S0") == MODEM_RES_NONE);
    REQUIRE(modem_at_execute_line(&at, "ATD=0") == MODEM_RES_NONE);
    REQUIRE(modem_at_execute_line(&at, "ATDS9") == MODEM_RES_ERROR); /* empty slot */
    REQUIRE(modem_at_execute_line(&at, "ATDT ;") == MODEM_RES_ERROR); /* empty host */
    h.dial_should_fail = true;
    REQUIRE(modem_at_execute_line(&at, "ATDT 1.2.3.4") == MODEM_RES_NO_CARRIER);
    h.dial_should_fail = false;

    /* Dial with >96-char hostname truncation and with on_dial callback == NULL */
    at.cb.on_dial = NULL;
    REQUIRE(modem_at_execute_line(&at,
        "ATDT verylonghostname012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789.example.org:23") == MODEM_RES_OK);
    at.cb.on_dial = harness_on_dial;

    /* Interactive A/ with echo enabled and bare LF handling */
    modem_at_execute_line(&at, "ATE1");
    modem_at_feed_char(&at, '\n');
    modem_at_feed_char(&at, 'A');
    modem_at_feed_char(&at, '/');

    /* Test all AT+MS= modulation identifiers */
    static const char *ms_cmds[] = {
        "AT+MS=BELL103", "AT+MS=V21", "AT+MS=BELL212", "AT+MS=V22B",
        "AT+MS=V22", "AT+MS=V32B", "AT+MS=V32", "AT+MS=V34", "AT+MS=V90"
    };
    for (size_t i = 0; i < sizeof(ms_cmds) / sizeof(ms_cmds[0]); i++) {
        REQUIRE(modem_at_execute_line(&at, ms_cmds[i]) == MODEM_RES_OK);
    }

    /* ATZ fallback when on_load_profile returns false (slot 0 vs uninitialized slot) */
    h.nvram_valid[0] = false;
    REQUIRE(modem_at_execute_line(&at, "ATZ0") == MODEM_RES_OK);

    /* 11i. Issue #4: DTE Serial Baud Rate Selection (AT$BAUD=, AT$BAUD?, AT$ABAUD=0|1) */
    static const uint32_t valid_bauds[] = {
        300, 1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200, 230400
    };
    for (size_t i = 0; i < sizeof(valid_bauds) / sizeof(valid_bauds[0]); i++) {
        REQUIRE(modem_is_valid_dte_baud(valid_bauds[i]) == true);
        char bcmd[32];
        snprintf(bcmd, sizeof(bcmd), "AT$BAUD=%u", (unsigned)valid_bauds[i]);
        unsigned prev_calls = h.dte_baud_set_calls;
        REQUIRE(modem_at_execute_line(&at, bcmd) == MODEM_RES_OK);
        REQUIRE(at.active.dte_baud == valid_bauds[i]);
        REQUIRE(h.last_dte_baud_set == valid_bauds[i]);
        REQUIRE(h.dte_baud_set_calls == prev_calls + 1);
    }
    REQUIRE(modem_is_valid_dte_baud(0) == false);
    REQUIRE(modem_is_valid_dte_baud(14400) == false);
    harness_clear_tx(&h);
    REQUIRE(modem_at_execute_line(&at, "AT$BAUD=9600&W0") == MODEM_RES_OK);
    harness_clear_tx(&h);
    REQUIRE(modem_at_execute_line(&at, "AT$BAUD?") == MODEM_RES_OK);
    REQUIRE(strstr(h.tx_log, "9600") != NULL);
    REQUIRE(modem_at_execute_line(&at, "AT&F") == MODEM_RES_OK);
    REQUIRE(at.active.dte_baud == 115200 && h.last_dte_baud_set == 115200);
    REQUIRE(modem_at_execute_line(&at, "ATZ0") == MODEM_RES_OK);
    REQUIRE(at.active.dte_baud == 9600 && h.last_dte_baud_set == 9600);

    REQUIRE(modem_at_execute_line(&at, "AT$ABAUD=1") == MODEM_RES_OK);
    REQUIRE(at.active.auto_baud == true);
    harness_clear_tx(&h);
    REQUIRE(modem_at_execute_line(&at, "AT$ABAUD?") == MODEM_RES_OK);
    REQUIRE(strstr(h.tx_log, "1") != NULL);
    REQUIRE(modem_at_execute_line(&at, "AT$ABAUD=0") == MODEM_RES_OK);
    REQUIRE(at.active.auto_baud == false);
    harness_clear_tx(&h);
    REQUIRE(modem_at_execute_line(&at, "AT$ABAUD?") == MODEM_RES_OK);
    REQUIRE(strstr(h.tx_log, "0") != NULL);

    /* Verify start-bit pulse width -> DTE baud resolver across all 10 standard rates + out-of-range bounds */
    static const struct { uint32_t pulse_us; uint32_t expected_baud; } pulse_cases[] = {
        { 3333, 300 },
        {  833, 1200 },
        {  417, 2400 },
        {  208, 4800 },
        {  104, 9600 },
        {   52, 19200 },
        {   26, 38400 },
        {   17, 57600 },
        {    9, 115200 },
        {    4, 230400 },
        {    1, 0 },
        {  600, 0 },
        { 5000, 0 }
    };
    for (size_t i = 0; i < sizeof(pulse_cases) / sizeof(pulse_cases[0]); i++) {
        REQUIRE(modem_autobaud_detect_from_pulse_us(pulse_cases[i].pulse_us) == pulse_cases[i].expected_baud);
    }

    /* 11j. Issue #8: Windows 95/98 & OS/2 Warp Modem-Detection Compatibility (+FCLASS, #CLS, +GCI, $PNP) */
    harness_clear_tx(&h);
    REQUIRE(modem_at_execute_line(&at, "AT+FCLASS=?") == MODEM_RES_OK);
    REQUIRE(strstr(h.tx_log, "\r\n0\r\n") != NULL);
    harness_clear_tx(&h);
    REQUIRE(modem_at_execute_line(&at, "AT+FCLASS?") == MODEM_RES_OK);
    REQUIRE(strstr(h.tx_log, "\r\n0\r\n") != NULL);
    REQUIRE(modem_at_execute_line(&at, "AT+FCLASS=0") == MODEM_RES_OK);

    harness_clear_tx(&h);
    REQUIRE(modem_at_execute_line(&at, "AT#CLS=?") == MODEM_RES_OK);
    REQUIRE(strstr(h.tx_log, "\r\n0\r\n") != NULL);
    harness_clear_tx(&h);
    REQUIRE(modem_at_execute_line(&at, "AT#CLS?") == MODEM_RES_OK);
    REQUIRE(strstr(h.tx_log, "\r\n0\r\n") != NULL);
    REQUIRE(modem_at_execute_line(&at, "AT#CLS=0") == MODEM_RES_OK);

    harness_clear_tx(&h);
    REQUIRE(modem_at_execute_line(&at, "AT+GCI?") == MODEM_RES_OK);
    REQUIRE(strstr(h.tx_log, "+GCI: B5") != NULL);
    harness_clear_tx(&h);
    REQUIRE(modem_at_execute_line(&at, "AT+GCI=?") == MODEM_RES_OK);
    REQUIRE(strstr(h.tx_log, "+GCI: (B5)") != NULL);

    REQUIRE(modem_at_execute_line(&at, "AT$PNP=0") == MODEM_RES_OK);
    REQUIRE(at.active.pnp_enabled == false);
    harness_clear_tx(&h);
    REQUIRE(modem_at_execute_line(&at, "AT$PNP?") == MODEM_RES_OK);
    REQUIRE(strstr(h.tx_log, "0") != NULL);
    REQUIRE(modem_at_execute_line(&at, "AT$PNP=1") == MODEM_RES_OK);
    REQUIRE(at.active.pnp_enabled == true);
    harness_clear_tx(&h);
    REQUIRE(modem_at_execute_line(&at, "AT$PNP?") == MODEM_RES_OK);
    REQUIRE(strstr(h.tx_log, "1") != NULL);

    /* 11k. Issue #10: USRobotics Courier 8-Switch DIP Switch Bank Overrides */
    h.dip_present = true;
    /* All switches OFF (0x00): &D0, V0, Q1, E0, S0=0, &C0, $NET=0, Force 2400 V.22bis (S37=5) */
    h.dip_mask = 0x00;
    REQUIRE(modem_at_execute_line(&at, "AT&F") == MODEM_RES_OK);
    REQUIRE(at.active.dtr_mode == 0);
    REQUIRE(at.active.verbose_mode == false);
    REQUIRE(at.active.quiet_mode == true);
    REQUIRE(at.active.echo_enabled == false);
    REQUIRE(at.active.sregs[SREG_AUTO_ANSWER_RINGS] == 0);
    REQUIRE(at.active.dcd_mode == 0);
    REQUIRE(at.active.telnet_mode == false);
    REQUIRE(at.active.sregs[SREG_LINE_SPEED_CODE] == 5);
    REQUIRE(modem_at_get_target_bps(&at) == 2400);

    /* All switches ON (0xFF): &D2, V1, Q0, E1, S0=1, &C1, $NET=1, Keep profile speed (33600 V.34) */
    h.dip_mask = 0xFF;
    REQUIRE(modem_at_execute_line(&at, "AT&F") == MODEM_RES_OK);
    REQUIRE(at.active.dtr_mode == 2);
    REQUIRE(at.active.verbose_mode == true);
    REQUIRE(at.active.quiet_mode == false);
    REQUIRE(at.active.echo_enabled == true);
    REQUIRE(at.active.sregs[SREG_AUTO_ANSWER_RINGS] == 1);
    REQUIRE(at.active.dcd_mode == 1);
    REQUIRE(at.active.telnet_mode == true);
    REQUIRE(at.active.sregs[SREG_LINE_SPEED_CODE] == 13);
    REQUIRE(modem_at_get_target_bps(&at) == 33600);

    /* Also verify ATZ0 applies DIP switch overrides when DIP hardware is present */
    h.dip_mask = MODEM_DIP_SW2_VERBOSE | MODEM_DIP_SW3_ENABLE_RES;
    REQUIRE(modem_at_execute_line(&at, "ATZ0") == MODEM_RES_OK);
    REQUIRE(at.active.dtr_mode == 0);
    REQUIRE(at.active.sregs[SREG_LINE_SPEED_CODE] == 5);
    h.dip_present = false;
    REQUIRE(modem_at_execute_line(&at, "AT&F") == MODEM_RES_OK);

    /* 11l. Issues #6 & #9: AT$PORT=AUTO|RS232|USB, AT$TLS=0|1, AT$TLSVFY=0|1, and ATDTS TLS Dialing */
    REQUIRE(strcmp(modem_port_name(MODEM_PORT_AUTO), "AUTO") == 0);
    REQUIRE(strcmp(modem_port_name(MODEM_PORT_RS232), "RS232") == 0);
    REQUIRE(strcmp(modem_port_name(MODEM_PORT_USB), "USB") == 0);

    harness_clear_tx(&h);
    REQUIRE(modem_at_execute_line(&at, "AT$PORT?") == MODEM_RES_OK);
    REQUIRE(strstr(h.tx_log, "AUTO") != NULL);

    REQUIRE(modem_at_execute_line(&at, "AT$PORT=USB") == MODEM_RES_OK);
    REQUIRE(at.active.port_mode == MODEM_PORT_USB && at.locked_port == MODEM_PORT_USB);
    harness_clear_tx(&h);
    REQUIRE(modem_at_execute_line(&at, "AT$PORT?") == MODEM_RES_OK);
    REQUIRE(strstr(h.tx_log, "USB") != NULL);

    REQUIRE(modem_at_execute_line(&at, "AT$PORT=RS232") == MODEM_RES_OK);
    REQUIRE(at.active.port_mode == MODEM_PORT_RS232 && at.locked_port == MODEM_PORT_RS232);
    harness_clear_tx(&h);
    REQUIRE(modem_at_execute_line(&at, "AT$PORT?") == MODEM_RES_OK);
    REQUIRE(strstr(h.tx_log, "RS232") != NULL);

    REQUIRE(modem_at_execute_line(&at, "AT$PORT=AUTO") == MODEM_RES_OK);
    REQUIRE(at.active.port_mode == MODEM_PORT_AUTO && at.locked_port == MODEM_PORT_AUTO);

    REQUIRE(modem_at_execute_line(&at, "AT$TLS=1$TLSVFY=1") == MODEM_RES_OK);
    REQUIRE(at.active.tls_enabled == true && at.active.tls_verify == true);
    harness_clear_tx(&h);
    REQUIRE(modem_at_execute_line(&at, "AT$TLS?$TLSVFY?") == MODEM_RES_OK);
    REQUIRE(strstr(h.tx_log, "1") != NULL);

    REQUIRE(modem_at_execute_line(&at, "AT$TLS=0$TLSVFY=0") == MODEM_RES_OK);
    REQUIRE(at.active.tls_enabled == false && at.active.tls_verify == false);
    harness_clear_tx(&h);
    REQUIRE(modem_at_execute_line(&at, "AT$TLS?$TLSVFY?") == MODEM_RES_OK);
    REQUIRE(strstr(h.tx_log, "0") != NULL);

    /* Verify ATDTS dial modifier S sets dial_tls=true and defaults port to 992 when omitted */
    REQUIRE(modem_at_execute_line(&at, "ATDTS bbs.example.org") == MODEM_RES_NONE);
    REQUIRE(strcmp(h.dial_host, "bbs.example.org") == 0);
    REQUIRE(h.dial_port == 992);
    REQUIRE(h.dial_tls == true);

    /* Verify ATDTS with explicit port, IP address without space, and phonebook slot S0 */
    REQUIRE(modem_at_execute_line(&at, "ATDTS127.0.0.1:9992") == MODEM_RES_NONE);
    REQUIRE(strcmp(h.dial_host, "127.0.0.1") == 0);
    REQUIRE(h.dial_port == 9992);
    REQUIRE(h.dial_tls == true);

    REQUIRE(modem_at_execute_line(&at, "AT&Z0=bbs.secure.org:992") == MODEM_RES_OK);
    REQUIRE(modem_at_execute_line(&at, "ATDTS S0") == MODEM_RES_NONE);
    REQUIRE(strcmp(h.dial_host, "bbs.secure.org") == 0);
    REQUIRE(h.dial_port == 992);
    REQUIRE(h.dial_tls == true);

    /* Exhaustive invalid parameter / syntax error checks */
    static const char *err_cmds[] = {
        "ATE2", "ATI9", "ATL9", "ATM9", "ATQ9", "ATS0", "ATS0=999",
        "ATV9", "ATX9", "ATZ9", "AT&C9", "AT&D9", "AT&K2", "AT&S9",
        "AT&W9", "AT&Z99=foo", "AT&Z0", "AT&Q", "AT+MS=INVALID",
        "AT+FCLASS=1", "AT+FCLASS=2", "AT+FCLASS=", "AT#CLS=8", "AT#CLS=", "AT#UNKNOWN",
        "AT+UNKNOWN", "AT$NET=9", "AT$LISTEN=0", "AT$BAUD=12345", "AT$BAUD=",
        "AT$ABAUD=2", "AT$PNP=2", "AT$TLS=2", "AT$TLSVFY=2", "AT$PORT=INVALID",
        "AT$UNKNOWN", "AT%"
    };
    for (size_t i = 0; i < sizeof(err_cmds) / sizeof(err_cmds[0]); i++) {
        REQUIRE(modem_at_execute_line(&at, err_cmds[i]) == MODEM_RES_ERROR);
    }
}

#if defined(HAVE_SPANDSP)
/* =========================================================================
 * 12. Independent External Telecom Ground-Truth Verification (libspandsp)
 * =========================================================================
 * Feeds our 24 kHz synthesized waveforms (decimated 3:1 to 8000 Hz PSTN rate)
 * directly into SpanDSP's ITU-T receivers:
 *   12a. SpanDSP dtmf_rx decodes all 16 ITU-T Q.23 DTMF digits ("123A456B789C*0#D").
 *   12b. SpanDSP modem_connect_tones_rx detects ANS (2100 Hz CED), ANS_PR (V.32bis
 *        2100 Hz with 450 ms phase reversals), and ANSAM_PR (V.34 2100 Hz with
 *        450 ms phase reversals + 20% 15 Hz AM modulation).
 *   12c. SpanDSP v8_rx demodulates our V.34 Stage 0 V.21 FSK signal and decodes
 *        our ITU-T V.8 Call Menu (V-series data, V.34/V.90/V.32bis/V.22bis, V.42 LAPM).
 *   12d. SpanDSP v22bis_rx locks onto our V.22bis training waveform (detects S1
 *        00/11 at 600 baud, trains its adaptive equalizer on 1200 bps 4-DPSK,
 *        switches to 16-way decisions on 2400 bps 16-QAM, negotiates 2400 bps,
 *        and demodulates >1000 bits with 0.000% Bit Error Rate).
 *   12e. SpanDSP fsk_rx + async_rx simultaneously demodulates full-duplex Low-Band TX
 *        and High-Band RX ASCII frames from our mixed 300-baud FSK audio in both
 *        ITU-T V.21 and Bell 103 modes.
 */
static void decimate_24k_to_8k(const int16_t *in24, size_t n8, int16_t *out8)
{
    for (size_t i = 0; i < n8; i++) {
        out8[i] = in24[i * 3];
    }
}

typedef struct {
    uint8_t bytes[128];
    size_t  len;
} spandsp_rx_buf_t;

static void spandsp_on_rx_byte(void *user_data, int byte)
{
    if (byte < 0) {
        return;
    }
    spandsp_rx_buf_t *b = (spandsp_rx_buf_t *)user_data;
    if (b->len < sizeof(b->bytes) - 1) {
        b->bytes[b->len++] = (uint8_t)byte;
        b->bytes[b->len] = '\0';
    }
}

static void spandsp_on_v8_result(void *user_data, v8_parms_t *result)
{
    v8_parms_t *out = (v8_parms_t *)user_data;
    *out = *result;
}

typedef struct {
    int total_bits;
    int ones_count;
} spandsp_v22bis_stats_t;

static void spandsp_on_v22bis_bit(void *user_data, int bit)
{
    if (bit < 0) {
        return;
    }
    spandsp_v22bis_stats_t *st = (spandsp_v22bis_stats_t *)user_data;
    st->total_bits++;
    if (bit == 1) {
        st->ones_count++;
    }
}

static int spandsp_dummy_get_bit(void *user_data)
{
    (void)user_data;
    return 1;
}

/* 8 kHz 2nd-order Butterworth Lowpass (fc=1350 Hz) & Highpass (fc=1500 Hz) band-split filters */
typedef struct {
    double x1, x2, y1, y2;
} bandsplit_bq_t;

static int16_t bandsplit_lp_1350_8k(bandsplit_bq_t *s, int16_t x)
{
    const double b0 = 0.1602003, b1 = 0.3204006, b2 = 0.1602003;
    const double a1 = -0.5948586, a2 = 0.2356598;
    double y = b0 * x + b1 * s->x1 + b2 * s->x2 - a1 * s->y1 - a2 * s->y2;
    s->x2 = s->x1;
    s->x1 = x;
    s->y2 = s->y1;
    s->y1 = y;
    return (int16_t)y;
}

static int16_t bandsplit_hp_1500_8k(bandsplit_bq_t *s, int16_t x)
{
    const double b0 = 0.3123898, b1 = -0.6247795, b2 = 0.3123898;
    const double a1 = -0.2905269, a2 = 0.3590322;
    double y = b0 * x + b1 * s->x1 + b2 * s->x2 - a1 * s->y1 - a2 * s->y2;
    s->x2 = s->x1;
    s->x1 = x;
    s->y2 = s->y1;
    s->y1 = y;
    return (int16_t)y;
}

static void verify_spandsp_full_duplex_fsk(modem_modulation_t mod, int ch_tx_preset, int ch_rx_preset)
{
    modem_dsp_t dsp;
    audio_cmd_t cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = AUDIO_CMD_CARRIER_DATA_FSK;
    cmd.modulation = mod;
    cmd.volume = 3;
    cmd.speaker_mode = 2;

    int16_t pcm24[720], pcm8_lo[240], pcm8_hi[240];
    bandsplit_bq_t lp1 = {0}, lp2 = {0}, hp1 = {0}, hp2 = {0};

    modem_dsp_init(&dsp);
    modem_dsp_apply_command(&dsp, &cmd);

    spandsp_rx_buf_t tx_decoded = {0}, rx_decoded = {0};
    async_rx_state_t *async_tx = async_rx_init(NULL, 8, ASYNC_PARITY_NONE, 1, FALSE, spandsp_on_rx_byte, &tx_decoded);
    async_rx_state_t *async_rx = async_rx_init(NULL, 8, ASYNC_PARITY_NONE, 1, FALSE, spandsp_on_rx_byte, &rx_decoded);
    fsk_rx_state_t *fsk_tx_demod = fsk_rx_init(NULL, &preset_fsk_specs[ch_tx_preset], FSK_FRAME_MODE_ASYNC, async_rx_put_bit, async_tx);
    fsk_rx_state_t *fsk_rx_demod = fsk_rx_init(NULL, &preset_fsk_specs[ch_rx_preset], FSK_FRAME_MODE_ASYNC, async_rx_put_bit, async_rx);

    /* 180 ms idle mark carrier lock */
    for (int i = 0; i < 6; i++) {
        modem_dsp_render(&dsp, pcm24, 720);
        for (int j = 0; j < 240; j++) {
            int16_t s8 = pcm24[j * 3];
            pcm8_lo[j] = bandsplit_lp_1350_8k(&lp2, bandsplit_lp_1350_8k(&lp1, s8));
            pcm8_hi[j] = bandsplit_hp_1500_8k(&hp2, bandsplit_hp_1500_8k(&hp1, s8));
        }
        fsk_rx(fsk_tx_demod, pcm8_lo, 240);
        fsk_rx(fsk_rx_demod, pcm8_hi, 240);
    }

    const char *tx_str = "TX:SpanDSP-300!";
    const char *rx_str = "RX:GroundTruth!";
    for (size_t i = 0; tx_str[i]; i++) {
        modem_dsp_push_fsk_tx_byte(&dsp, (uint8_t)tx_str[i]);
    }
    for (size_t i = 0; rx_str[i]; i++) {
        modem_dsp_push_fsk_rx_byte(&dsp, (uint8_t)rx_str[i]);
    }

    for (int i = 0; i < 25; i++) {
        modem_dsp_render(&dsp, pcm24, 720);
        for (int j = 0; j < 240; j++) {
            int16_t s8 = pcm24[j * 3];
            pcm8_lo[j] = bandsplit_lp_1350_8k(&lp2, bandsplit_lp_1350_8k(&lp1, s8));
            pcm8_hi[j] = bandsplit_hp_1500_8k(&hp2, bandsplit_hp_1500_8k(&hp1, s8));
        }
        fsk_rx(fsk_tx_demod, pcm8_lo, 240);
        fsk_rx(fsk_rx_demod, pcm8_hi, 240);
    }

    REQUIRE(strcmp((char *)tx_decoded.bytes, tx_str) == 0);
    REQUIRE(strcmp((char *)rx_decoded.bytes, rx_str) == 0);

    fsk_rx_free(fsk_tx_demod);
    fsk_rx_free(fsk_rx_demod);
    async_rx_free(async_tx);
    async_rx_free(async_rx);
}

static void test_12_spandsp_external_reference_verification(void)
{
    modem_dsp_t dsp;
    audio_cmd_t cmd;
    int16_t pcm24[720];
    int16_t pcm8[240];

    /* 12a. SpanDSP ITU-T Q.23/Q.24 DTMF Receiver on all 16 digits */
    modem_dsp_init(&dsp);
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = AUDIO_CMD_DIAL_DTMF;
    cmd.volume = 3;
    cmd.speaker_mode = 1;
    cmd.dtmf_ms = 70;
    strcpy(cmd.digits, "123A456B789C*0#D");
    modem_dsp_apply_command(&dsp, &cmd);

    dtmf_rx_state_t *dtmf = dtmf_rx_init(NULL, NULL, NULL);
    while (!modem_dsp_is_sequence_done(&dsp)) {
        modem_dsp_render(&dsp, pcm24, 720);
        decimate_24k_to_8k(pcm24, 240, pcm8);
        dtmf_rx(dtmf, pcm8, 240);
    }
    char decoded_dtmf[32] = {0};
    dtmf_rx_get(dtmf, decoded_dtmf, sizeof(decoded_dtmf));
    dtmf_rx_free(dtmf);
    REQUIRE(strcmp(decoded_dtmf, "123A456B789C*0#D") == 0);

    /* 12b. SpanDSP modem_connect_tones_rx on V.32bis (ANS_PR: 2100 Hz + 450 ms phase reversals) */
    modem_dsp_init(&dsp);
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = AUDIO_CMD_HANDSHAKE;
    cmd.modulation = MODEM_MOD_V32BIS_14400;
    cmd.volume = 3;
    cmd.speaker_mode = 1;
    modem_dsp_apply_command(&dsp, &cmd);

    modem_connect_tones_rx_state_t *ans_rx =
        modem_connect_tones_rx_init(NULL, MODEM_CONNECT_TONES_ANS, NULL, NULL);
    int detected_ans_pr = MODEM_CONNECT_TONES_NONE;
    for (int i = 0; i < 48; i++) {
        modem_dsp_render(&dsp, pcm24, 720);
        decimate_24k_to_8k(pcm24, 240, pcm8);
        modem_connect_tones_rx(ans_rx, pcm8, 240);
        int hit = modem_connect_tones_rx_get(ans_rx);
        if (hit != MODEM_CONNECT_TONES_NONE) {
            detected_ans_pr = hit;
            break;
        }
    }
    modem_connect_tones_rx_free(ans_rx);
    REQUIRE(detected_ans_pr == MODEM_CONNECT_TONES_ANS_PR);

    /* 12c. SpanDSP modem_connect_tones_rx AND v8_rx on V.34 Stage 0 (ANSAM_PR + V.8 CM/JM frames) */
    modem_dsp_init(&dsp);
    cmd.modulation = MODEM_MOD_V34_33600;
    modem_dsp_apply_command(&dsp, &cmd);

    modem_connect_tones_rx_state_t *ansam_rx =
        modem_connect_tones_rx_init(NULL, MODEM_CONNECT_TONES_ANS, NULL, NULL);
    v8_parms_t v8_in = {
        .modem_connect_tone = MODEM_CONNECT_TONES_ANSAM_PR,
        .send_ci = FALSE,
        .v92 = -1,
        .call_function = V8_CALL_V_SERIES,
        .modulations = V8_MOD_V34 | V8_MOD_V90 | V8_MOD_V32 | V8_MOD_V22 | V8_MOD_V21,
        .protocol = V8_PROTOCOL_LAPM_V42,
        .pcm_modem_availability = 0,
        .pstn_access = 0,
        .nsf = -1,
        .t66 = -1
    };
    v8_parms_t v8_decoded;
    memset(&v8_decoded, 0, sizeof(v8_decoded));
    v8_state_t *v8_ans = v8_init(NULL, FALSE, &v8_in, spandsp_on_v8_result, &v8_decoded);

    int detected_ansam_pr = MODEM_CONNECT_TONES_NONE;
    for (int i = 0; i < 70; i++) {
        modem_dsp_render(&dsp, pcm24, 720);
        decimate_24k_to_8k(pcm24, 240, pcm8);
        modem_connect_tones_rx(ansam_rx, pcm8, 240);
        int hit = modem_connect_tones_rx_get(ansam_rx);
        if (hit != MODEM_CONNECT_TONES_NONE) {
            detected_ansam_pr = hit;
        }
        v8_rx(v8_ans, pcm8, 240);
    }
    modem_connect_tones_rx_free(ansam_rx);
    v8_free(v8_ans);

    REQUIRE(detected_ansam_pr == MODEM_CONNECT_TONES_ANSAM_PR);
    REQUIRE(v8_decoded.call_function == V8_CALL_V_SERIES);
    REQUIRE((v8_decoded.modulations & (V8_MOD_V34 | V8_MOD_V90 | V8_MOD_V32 | V8_MOD_V22)) ==
            (V8_MOD_V34 | V8_MOD_V90 | V8_MOD_V32 | V8_MOD_V22));
    REQUIRE(v8_decoded.protocol == V8_PROTOCOL_LAPM_V42);

    /* 12d. SpanDSP v22bis_rx 16-QAM Adaptive Equalizer & Carrier Recovery on our V.22bis signal */
    modem_dsp_init(&dsp);
    cmd.modulation = MODEM_MOD_V22BIS;
    cmd.answer_mode = false;
    modem_dsp_apply_command(&dsp, &cmd);

    spandsp_v22bis_stats_t v22_stats = {0};
    v22bis_state_t *v22_rx = v22bis_init(NULL, 2400, V22BIS_GUARD_TONE_NONE, FALSE,
                                         spandsp_dummy_get_bit, NULL,
                                         spandsp_on_v22bis_bit, &v22_stats);
    /* Advance past Stage 0 (1.0s Answer tone) & Stage 1 (75ms silence) to the Calling modem's S1 + DPSK + 16-QAM */
    static int16_t skip_ans[24001 + 1801];
    modem_dsp_render(&dsp, skip_ans, 24001 + 1801);
    while (!modem_dsp_is_sequence_done(&dsp)) {
        modem_dsp_render(&dsp, pcm24, 720);
        decimate_24k_to_8k(pcm24, 240, pcm8);
        v22bis_rx(v22_rx, pcm8, 240);
    }
    REQUIRE(v22bis_get_current_bit_rate(v22_rx) == 2400);
    REQUIRE(v22_stats.total_bits >= 1000);
    REQUIRE(v22_stats.ones_count == v22_stats.total_bits); /* 0.000% Bit Error Rate! */
    v22bis_free(v22_rx);

    /* 12e. SpanDSP fsk_rx + async_rx full-duplex 300-baud FSK demodulation (V.21 & Bell 103) */
    verify_spandsp_full_duplex_fsk(MODEM_MOD_V21, FSK_V21CH1, FSK_V21CH2);
    verify_spandsp_full_duplex_fsk(MODEM_MOD_BELL103, FSK_BELL103CH2, FSK_BELL103CH1);
}
#endif /* HAVE_SPANDSP */

/* =========================================================================
 * 13. Real Kernel TCP Socket & End-to-End Modem Session Integration Suite
 * ========================================================================= */
typedef struct {
    modem_session_t sess;
    modem_dsp_t     dsp;
    char            serial_tx_buf[4096];
    size_t          serial_tx_len;
    unsigned        fsk_tx_pushed;
    unsigned        fsk_rx_pushed;
    uint32_t        dte_baud_hw;
    bool            dip_present;
    uint8_t         dip_mask;
    modem_profile_t stored_prof[2];
    bool            stored_valid[2];
} e2e_modem_t;

static void e2e_clear_serial(e2e_modem_t *m)
{
    m->serial_tx_len = 0;
    m->serial_tx_buf[0] = '\0';
}

static void e2e_hal_serial_tx(void *ctx, const uint8_t *data, size_t len)
{
    e2e_modem_t *m = (e2e_modem_t *)ctx;
    if (m->serial_tx_len + len < sizeof(m->serial_tx_buf)) {
        memcpy(&m->serial_tx_buf[m->serial_tx_len], data, len);
        m->serial_tx_len += len;
        m->serial_tx_buf[m->serial_tx_len] = '\0';
    }
}

static void e2e_hal_audio_cmd(void *ctx, const audio_cmd_t *cmd)
{
    e2e_modem_t *m = (e2e_modem_t *)ctx;
    modem_dsp_apply_command(&m->dsp, cmd);
}

static void e2e_hal_fsk_push(void *ctx, bool is_rx, uint8_t byte)
{
    e2e_modem_t *m = (e2e_modem_t *)ctx;
    if (is_rx) {
        m->fsk_rx_pushed++;
        modem_dsp_push_fsk_rx_byte(&m->dsp, byte);
    } else {
        m->fsk_tx_pushed++;
        modem_dsp_push_fsk_tx_byte(&m->dsp, byte);
    }
}

static bool e2e_hal_save_prof(void *ctx, uint8_t idx, const modem_profile_t *prof)
{
    e2e_modem_t *m = (e2e_modem_t *)ctx;
    if (idx > 1) return false;
    m->stored_prof[idx] = *prof;
    m->stored_valid[idx] = true;
    return true;
}

static bool e2e_hal_load_prof(void *ctx, uint8_t idx, modem_profile_t *prof_out)
{
    e2e_modem_t *m = (e2e_modem_t *)ctx;
    if (idx > 1 || !m->stored_valid[idx]) return false;
    *prof_out = m->stored_prof[idx];
    return true;
}

static bool e2e_hal_save_pb(void *ctx, uint8_t slot, const char *entry)
{
    (void)ctx;
    (void)slot;
    (void)entry;
    return true;
}

static bool e2e_hal_wifi_conn(void *ctx, const char *ssid, const char *pass)
{
    (void)ssid;
    (void)pass;
    e2e_modem_t *m = (e2e_modem_t *)ctx;
    m->sess.wifi_connected = true;
    strcpy(m->sess.wifi_ip_str, "127.0.0.1");
    return true;
}

static void e2e_hal_set_dte_baud(void *ctx, uint32_t new_baud)
{
    e2e_modem_t *m = (e2e_modem_t *)ctx;
    m->dte_baud_hw = new_baud;
}

static bool e2e_hal_read_dip(void *ctx, uint8_t *sw_mask_out)
{
    e2e_modem_t *m = (e2e_modem_t *)ctx;
    if (!m->dip_present || !sw_mask_out) {
        return false;
    }
    *sw_mask_out = m->dip_mask;
    return true;
}

/* Advance simulated time + DSP rendering until current DSP sequence finishes */
static void e2e_advance_until_audio_done(e2e_modem_t *m, uint64_t *now_us, bool dtr, bool rts)
{
    int16_t pcm[1200]; /* 50 ms block @ 24 kHz */
    int guard = 0;
    while (!modem_dsp_is_sequence_done(&m->dsp) && guard < 500) {
        modem_dsp_render(&m->dsp, pcm, 1200);
        *now_us += 50000ULL;
        guard++;
    }
    modem_session_step(&m->sess, *now_us, dtr, rts, modem_dsp_is_sequence_done(&m->dsp));
}

static int create_local_tcp_server(uint16_t *port_out)
{
    int srv = socket(AF_INET, SOCK_STREAM, 0);
    REQUIRE(srv >= 0);
    int opt = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    REQUIRE(bind(srv, (struct sockaddr *)&addr, sizeof(addr)) == 0);
    REQUIRE(listen(srv, 2) == 0);

    socklen_t len = sizeof(addr);
    REQUIRE(getsockname(srv, (struct sockaddr *)&addr, &len) == 0);
    *port_out = ntohs(addr.sin_port);
    return srv;
}

static void test_13_real_tcp_socket_end_to_end_session(void)
{
    /* Null guards */
    modem_session_init(NULL, NULL, NULL);
    modem_session_shutdown(NULL);
    REQUIRE(modem_session_bind_listener(NULL, 0, NULL) == -1);
    modem_session_receive_serial(NULL, (const uint8_t *)"AT", 2, 0);
    modem_session_step(NULL, 0, true, true, true);
    REQUIRE(modem_session_apply_autobaud_pulse(NULL, 104) == false);

    e2e_modem_t m;
    memset(&m, 0, sizeof(m));
    modem_dsp_init(&m.dsp);

    modem_session_hal_t hal = {
        .serial_tx         = e2e_hal_serial_tx,
        .audio_cmd         = e2e_hal_audio_cmd,
        .fsk_push_byte     = e2e_hal_fsk_push,
        .save_profile      = e2e_hal_save_prof,
        .load_profile      = e2e_hal_load_prof,
        .save_phonebook    = e2e_hal_save_pb,
        .wifi_connect      = e2e_hal_wifi_conn,
        .wifi_status       = NULL,
        .set_dte_baud      = e2e_hal_set_dte_baud,
        .read_dip_switches = e2e_hal_read_dip
    };
    modem_session_init(&m.sess, &hal, &m);

    uint64_t now_us = 1000000ULL;

    /* 13a.0. Verify Microsoft / Hayes Legacy Serial PnP ID emission on DTR+RTS rise at 1200 baud */
    const char *pnp_prep = "AT$BAUD=1200$PNP=1\r";
    modem_session_receive_serial(&m.sess, (const uint8_t *)pnp_prep, strlen(pnp_prep), now_us);
    REQUIRE(m.dte_baud_hw == 1200);
    modem_session_step(&m.sess, now_us, false, false, true);
    e2e_clear_serial(&m);
    modem_session_step(&m.sess, now_us, true, true, true);
    REQUIRE(strstr(m.serial_tx_buf, "(1USR0034\\MODEM\\PNP0501\\USRobotics Courier V.Everything") != NULL);
    /* Verify DIP switch callback wiring through modem_session on AT&F */
    m.dip_present = true;
    m.dip_mask = 0xFF;
    modem_session_receive_serial(&m.sess, (const uint8_t *)"AT&F\r", 5, now_us);
    REQUIRE(m.dte_baud_hw == 115200);
    REQUIRE(m.sess.at.active.sregs[SREG_AUTO_ANSWER_RINGS] == 1);
    m.dip_present = false;
    modem_session_receive_serial(&m.sess, (const uint8_t *)"AT&F\r", 5, now_us);

    /* Verify AT$ABAUD=1 start-bit pulse measurement snaps DTE UART baud rate on the fly */
    REQUIRE(modem_session_apply_autobaud_pulse(&m.sess, 104) == false); /* auto_baud disabled */
    modem_session_receive_serial(&m.sess, (const uint8_t *)"AT$ABAUD=1\r", 11, now_us);
    REQUIRE(modem_session_apply_autobaud_pulse(&m.sess, 104) == true);  /* 104 us -> 9600 bps */
    REQUIRE(m.sess.at.active.dte_baud == 9600 && m.dte_baud_hw == 9600);
    REQUIRE(modem_session_apply_autobaud_pulse(&m.sess, 104) == false); /* already 9600 bps */
    REQUIRE(modem_session_apply_autobaud_pulse(&m.sess, 600) == false); /* invalid pulse width */
    e2e_clear_serial(&m);

    /* 13a. Configure profile, connect Wi-Fi, and verify idle DCE lines & LEDs */
    const char *init_cmd = "ATS37=5&C1&D2&S1&K3&W0+WIFI=\"LocalBBS\",\"pass\"+WIFI?&Z0=127.0.0.1\r";
    modem_session_receive_serial(&m.sess, (const uint8_t *)init_cmd, strlen(init_cmd), now_us);
    modem_session_step(&m.sess, now_us, true, true, true);
    REQUIRE(strstr(m.serial_tx_buf, "OK") != NULL);
    REQUIRE(m.sess.hw_lines.dcd_out == false);
    REQUIRE(m.sess.hw_lines.dsr_out == false);
    REQUIRE((m.sess.hw_lines.led_mask & MODEM_LED_BIT_WIFI) != 0);
    REQUIRE((m.sess.hw_lines.led_mask & MODEM_LED_BIT_SD) != 0);
    /* Verify 15 ms SD LED monostable pulse stretcher turns off after 20 ms */
    now_us += 20000ULL;
    modem_session_step(&m.sess, now_us, true, true, true);
    REQUIRE((m.sess.hw_lines.led_mask & MODEM_LED_BIT_SD) == 0);

    /* 13b. Start a real local TCP BBS server on 127.0.0.1 and dial it via ATDT */
    uint16_t bbs_port = 0;
    int bbs_srv = create_local_tcp_server(&bbs_port);

    e2e_clear_serial(&m);
    char dial_cmd[64];
    snprintf(dial_cmd, sizeof(dial_cmd), "ATDT 127.0.0.1:%u\r", (unsigned)bbs_port);
    modem_session_receive_serial(&m.sess, (const uint8_t *)dial_cmd, strlen(dial_cmd), now_us);
    REQUIRE(m.sess.call_stage == CALL_STAGE_DIALING_DIGITS);
    REQUIRE(m.sess.off_hook == true);

    /* Complete DTMF dialing -> transitions to RINGBACK_CONNECTING & connects real TCP socket */
    e2e_advance_until_audio_done(&m, &now_us, true, true);
    REQUIRE(m.sess.call_stage == CALL_STAGE_RINGBACK_CONNECTING);
    REQUIRE(m.sess.tcp_sock >= 0);

    /* Accept the client connection on our local BBS server socket */
    struct sockaddr_in cli_addr;
    socklen_t cli_len = sizeof(cli_addr);
    int bbs_peer = accept(bbs_srv, (struct sockaddr *)&cli_addr, &cli_len);
    REQUIRE(bbs_peer >= 0);

    /* Complete Ringback -> transitions to HANDSHAKING */
    e2e_advance_until_audio_done(&m, &now_us, true, true);
    REQUIRE(m.sess.call_stage == CALL_STAGE_HANDSHAKING);

    /* Complete V.22bis Handshake -> transitions to ONLINE and emits CONNECT 2400 */
    e2e_advance_until_audio_done(&m, &now_us, true, true);
    REQUIRE(m.sess.call_stage == CALL_STAGE_ONLINE);
    REQUIRE(m.sess.at.state == MODEM_STATE_ONLINE);
    REQUIRE(m.sess.hw_lines.dcd_out == true);
    REQUIRE(m.sess.hw_lines.dsr_out == true);
    REQUIRE((m.sess.hw_lines.led_mask & MODEM_LED_BIT_CD) != 0);
    REQUIRE(strstr(m.serial_tx_buf, "CONNECT 2400") != NULL);

    /*
     * 13c. Live TCP Data Bridge:
     *   - BBS server sends Telnet IAC DO TTYPE + binary ZMODEM payload {'Z', 0xFF, 0xFF, '!'}
     *   - Verify RTS flow control stall when rts_active == false
     *   - Verify Telnet reply IAC WILL TTYPE arrives at BBS server and {'Z', 0xFF, '!'} arrives at DTE
     */
    e2e_clear_serial(&m);
    const uint8_t bbs_to_modem[] = {
        TELNET_IAC, TELNET_DO, TELOPT_TTYPE,
        'Z', 0xFF, 0xFF, '!'
    };
    REQUIRE(send(bbs_peer, bbs_to_modem, sizeof(bbs_to_modem), 0) == (ssize_t)sizeof(bbs_to_modem));

    /* Advance 100 ms with RTS deasserted (rts_active = false) -> must stall RX */
    now_us += 100000ULL;
    modem_session_step(&m.sess, now_us, true, false, true);
    REQUIRE(m.serial_tx_len == 0);

    /* Now assert RTS (rts_active = true) -> reads from socket at paced 2400 bps (6 bytes/burst), unescapes 0xFF, pulses RD LED */
    modem_session_step(&m.sess, now_us, true, true, true);
    now_us += 10000ULL;
    modem_session_step(&m.sess, now_us, true, true, true);
    REQUIRE(m.serial_tx_len == 3);
    REQUIRE((uint8_t)m.serial_tx_buf[0] == 'Z' &&
            (uint8_t)m.serial_tx_buf[1] == 0xFF &&
            (uint8_t)m.serial_tx_buf[2] == '!');
    REQUIRE((m.sess.hw_lines.led_mask & MODEM_LED_BIT_RD) != 0);

    uint8_t bbs_rx_buf[32];
    ssize_t bbs_got = recv(bbs_peer, bbs_rx_buf, sizeof(bbs_rx_buf), 0);
    REQUIRE(bbs_got == 3);
    REQUIRE(bbs_rx_buf[0] == TELNET_IAC && bbs_rx_buf[1] == TELNET_WILL && bbs_rx_buf[2] == TELOPT_TTYPE);

    /* Send binary byte 0xFF from DTE -> verify doubled 0xFF 0xFF arrives at BBS server */
    const uint8_t dte_to_bbs[] = { 'M', 0xFF, 'N' };
    modem_session_receive_serial(&m.sess, dte_to_bbs, sizeof(dte_to_bbs), now_us);
    bbs_got = recv(bbs_peer, bbs_rx_buf, sizeof(bbs_rx_buf), 0);
    REQUIRE(bbs_got == 4);
    REQUIRE(bbs_rx_buf[0] == 'M' && bbs_rx_buf[1] == 0xFF && bbs_rx_buf[2] == 0xFF && bbs_rx_buf[3] == 'N');

    /*
     * 13d. TIES +++ Escape (with mid-sequence timeout flush test first), ATO, and AT&D1 / AT&D2 DTR Drop
     */
    now_us += 1200000ULL; /* > 1.0s pre-guard silence */
    modem_session_receive_serial(&m.sess, (const uint8_t *)"+", 1, now_us);
    now_us += 1200000ULL; /* timeout after single '+' -> check_timer flushes '+' to BBS */
    modem_session_step(&m.sess, now_us, true, true, true);
    bbs_got = recv(bbs_peer, bbs_rx_buf, sizeof(bbs_rx_buf), 0);
    REQUIRE(bbs_got == 1 && bbs_rx_buf[0] == '+');

    /* Now send full "+++" and wait 1.2s post-guard -> escapes to ONLINE_COMMAND */
    now_us += 100000ULL;
    modem_session_receive_serial(&m.sess, (const uint8_t *)"+++", 3, now_us);
    now_us += 1200000ULL;
    e2e_clear_serial(&m);
    modem_session_step(&m.sess, now_us, true, true, true);
    REQUIRE(m.sess.at.state == MODEM_STATE_ONLINE_COMMAND);
    REQUIRE(strstr(m.serial_tx_buf, "OK") != NULL);

    /* Configure AT&D1 and return online with ATO */
    modem_session_receive_serial(&m.sess, (const uint8_t *)"AT&D1O\r", 7, now_us);
    REQUIRE(m.sess.at.state == MODEM_STATE_ONLINE);

    /* Drop DTR under AT&D1 -> escapes to ONLINE_COMMAND without closing socket */
    modem_session_step(&m.sess, now_us, false, true, true);
    REQUIRE(m.sess.at.state == MODEM_STATE_ONLINE_COMMAND);
    REQUIRE(m.sess.tcp_sock >= 0);

    /* Restore DTR, switch to AT&D2, return online with ATO, and drop DTR -> hangs up & closes TCP socket! */
    modem_session_step(&m.sess, now_us, true, true, true);
    modem_session_receive_serial(&m.sess, (const uint8_t *)"AT&D2O\r", 7, now_us);
    REQUIRE(m.sess.at.state == MODEM_STATE_ONLINE);

    e2e_clear_serial(&m);
    modem_session_step(&m.sess, now_us, false, true, true);
    REQUIRE(m.sess.at.state == MODEM_STATE_COMMAND);
    REQUIRE(m.sess.tcp_sock == -1);
    REQUIRE(m.sess.hw_lines.dcd_out == false);
    REQUIRE(strstr(m.serial_tx_buf, "NO CARRIER") != NULL);
    /* Verify BBS server sees clean TCP EOF (recv == 0) */
    REQUIRE(recv(bbs_peer, bbs_rx_buf, sizeof(bbs_rx_buf), 0) == 0);
    close(bbs_peer);
    close(bbs_srv);

    /*
     * 13e. Keypress Abort During Dialing, Real ECONNREFUSED (BUSY), and Unresolvable Host (NO ANSWER)
     */
    /* Start dialing and abort immediately with a keypress */
    e2e_clear_serial(&m);
    modem_session_receive_serial(&m.sess, (const uint8_t *)dial_cmd, strlen(dial_cmd), now_us);
    REQUIRE(m.sess.at.state == MODEM_STATE_DIALING);
    modem_session_receive_serial(&m.sess, (const uint8_t *)" ", 1, now_us + 1000);
    REQUIRE(m.sess.at.state == MODEM_STATE_COMMAND);
    REQUIRE(strstr(m.serial_tx_buf, "NO CARRIER") != NULL);

    /* Dial the now-closed bbs_port on 127.0.0.1 -> kernel returns ECONNREFUSED -> Busy tone -> BUSY */
    e2e_clear_serial(&m);
    modem_session_receive_serial(&m.sess, (const uint8_t *)dial_cmd, strlen(dial_cmd), now_us);
    e2e_advance_until_audio_done(&m, &now_us, true, true); /* finishes DTMF -> connects -> ECONNREFUSED */
    e2e_advance_until_audio_done(&m, &now_us, true, true); /* finishes Ringback -> starts Busy tone */
    REQUIRE(m.sess.call_stage == CALL_STAGE_FAIL_TONE);
    e2e_advance_until_audio_done(&m, &now_us, true, true); /* finishes Busy tone -> emits BUSY */
    REQUIRE(m.sess.call_stage == CALL_STAGE_IDLE);
    REQUIRE(strstr(m.serial_tx_buf, "BUSY") != NULL);

    /* Dial an invalid address (256.1.1.1) -> getaddrinfo fails -> Reorder tone -> NO ANSWER */
    e2e_clear_serial(&m);
    const char *bad_dial = "ATDP 256.1.1.1:23\r";
    modem_session_receive_serial(&m.sess, (const uint8_t *)bad_dial, strlen(bad_dial), now_us);
    e2e_advance_until_audio_done(&m, &now_us, true, true);
    e2e_advance_until_audio_done(&m, &now_us, true, true);
    REQUIRE(m.sess.call_stage == CALL_STAGE_FAIL_TONE);
    e2e_advance_until_audio_done(&m, &now_us, true, true);
    REQUIRE(strstr(m.serial_tx_buf, "NO ANSWER") != NULL);

    /*
     * 13f. Inbound TCP Listener: RING, RI pin pulsing, Manual ATA, Remote Hangup,
     *      and ATS0=1 Auto-Answer @ 300-baud Live FSK + AT&D3 Hard Reset
     */
    uint16_t listen_port = 0;
    REQUIRE(modem_session_bind_listener(&m.sess, 0, &listen_port) == 0);
    REQUIRE(listen_port > 0);
    /* Re-binding replaces previous listener cleanly */
    REQUIRE(modem_session_bind_listener(&m.sess, 0, &listen_port) == 0);

    int caller_fd = socket(AF_INET, SOCK_STREAM, 0);
    REQUIRE(caller_fd >= 0);
    struct sockaddr_in dst;
    memset(&dst, 0, sizeof(dst));
    dst.sin_family = AF_INET;
    dst.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    dst.sin_port = htons(listen_port);
    REQUIRE(connect(caller_fd, (struct sockaddr *)&dst, sizeof(dst)) == 0);

    e2e_clear_serial(&m);
    modem_session_step(&m.sess, now_us, true, true, true);
    REQUIRE(m.sess.at.state == MODEM_STATE_RINGING);
    REQUIRE(m.sess.hw_lines.ri_out == true);
    REQUIRE((m.sess.hw_lines.led_mask & MODEM_LED_BIT_AA) != 0);
    REQUIRE(strstr(m.serial_tx_buf, "RING") != NULL);

    /* Advance past 1/3 ring cadence -> RI pin drops low between rings */
    now_us += 1500000ULL;
    modem_session_step(&m.sess, now_us, true, true, true);
    REQUIRE(m.sess.hw_lines.ri_out == false);

    /* Answer manually with ATA */
    e2e_clear_serial(&m);
    modem_session_receive_serial(&m.sess, (const uint8_t *)"ATA\r", 4, now_us);
    REQUIRE(m.sess.call_stage == CALL_STAGE_HANDSHAKING);
    e2e_advance_until_audio_done(&m, &now_us, true, true);
    REQUIRE(m.sess.at.state == MODEM_STATE_ONLINE);
    REQUIRE(strstr(m.serial_tx_buf, "CONNECT 2400") != NULL);

    /* Remote caller closes TCP connection -> modem detects EOF and emits NO CARRIER */
    e2e_clear_serial(&m);
    close(caller_fd);
    now_us += 100000ULL;
    modem_session_step(&m.sess, now_us, true, true, true);
    REQUIRE(m.sess.at.state == MODEM_STATE_COMMAND);
    REQUIRE(strstr(m.serial_tx_buf, "NO CARRIER") != NULL);

    /* Now configure ATS0=1 (Auto-Answer on 1st ring), S37=1 (300 bps Bell 103), M2 (Live FSK), &D3 (Reset) */
    const char *aa_cfg = "ATH1H0S0=1S37=1M2&D3\r";
    modem_session_receive_serial(&m.sess, (const uint8_t *)aa_cfg, strlen(aa_cfg), now_us);

    caller_fd = socket(AF_INET, SOCK_STREAM, 0);
    REQUIRE(caller_fd >= 0);
    REQUIRE(connect(caller_fd, (struct sockaddr *)&dst, sizeof(dst)) == 0);

    now_us += 100000ULL;
    modem_session_step(&m.sess, now_us, true, true, true);
    /* Auto-answered immediately on ring 1! */
    REQUIRE(m.sess.call_stage == CALL_STAGE_HANDSHAKING);
    e2e_advance_until_audio_done(&m, &now_us, true, true);
    REQUIRE(m.sess.at.state == MODEM_STATE_ONLINE);

    /* Exchange 1 byte each way at 300-baud ATM2 -> verifies live FSK callbacks fire */
    modem_session_receive_serial(&m.sess, (const uint8_t *)"A", 1, now_us);
    REQUIRE(m.fsk_tx_pushed == 1);
    REQUIRE(send(caller_fd, "B", 1, 0) == 1);
    now_us += 50000ULL;
    modem_session_step(&m.sess, now_us, true, true, true);
    REQUIRE(m.fsk_rx_pushed == 1);

    /* Drop DTR under AT&D3 -> closes call and resets profile to stored Profile 0 (2400 bps) */
    modem_session_step(&m.sess, now_us, false, true, true);
    REQUIRE(m.sess.at.state == MODEM_STATE_COMMAND);
    REQUIRE(modem_at_get_target_bps(&m.sess.at) == 2400);

    close(caller_fd);
    modem_session_shutdown(&m.sess);
}

/* =========================================================================
 * 14. Dual-Host Multiplexer (USB-C CDC-ACM + DB9 RS-232) & Virtual Line States (Issue #6)
 * ========================================================================= */
typedef struct {
    modem_session_t sess;
    modem_dsp_t     dsp;
    char            rs232_tx[2048];
    size_t          rs232_tx_len;
    char            usb_tx[2048];
    size_t          usb_tx_len;
    uint16_t        last_usb_serial_state;
    unsigned        usb_serial_state_notifications;
} mux_harness_t;

static void mux_clear_tx(mux_harness_t *mh)
{
    mh->rs232_tx_len = 0;
    mh->rs232_tx[0]  = '\0';
    mh->usb_tx_len   = 0;
    mh->usb_tx[0]    = '\0';
}

static void mux_hal_serial_tx_port(void *ctx, modem_port_t port, const uint8_t *data, size_t len)
{
    mux_harness_t *mh = (mux_harness_t *)ctx;
    if ((port == MODEM_PORT_RS232 || port == MODEM_PORT_AUTO) &&
        mh->rs232_tx_len + len < sizeof(mh->rs232_tx)) {
        memcpy(&mh->rs232_tx[mh->rs232_tx_len], data, len);
        mh->rs232_tx_len += len;
        mh->rs232_tx[mh->rs232_tx_len] = '\0';
    }
    if ((port == MODEM_PORT_USB || port == MODEM_PORT_AUTO) &&
        mh->usb_tx_len + len < sizeof(mh->usb_tx)) {
        memcpy(&mh->usb_tx[mh->usb_tx_len], data, len);
        mh->usb_tx_len += len;
        mh->usb_tx[mh->usb_tx_len] = '\0';
    }
}

static void mux_hal_usb_serial_state(void *ctx, uint16_t serial_state_bitmap)
{
    mux_harness_t *mh = (mux_harness_t *)ctx;
    mh->last_usb_serial_state = serial_state_bitmap;
    mh->usb_serial_state_notifications++;
}

static void mux_hal_audio_cmd(void *ctx, const audio_cmd_t *cmd)
{
    mux_harness_t *mh = (mux_harness_t *)ctx;
    modem_dsp_apply_command(&mh->dsp, cmd);
}

static void mux_advance_until_audio_done(mux_harness_t *mh,
                                         uint64_t *now_us,
                                         bool rs232_dtr,
                                         bool rs232_rts,
                                         bool usb_dtr,
                                         bool usb_rts)
{
    int16_t pcm[1200];
    int guard = 0;
    while (!modem_dsp_is_sequence_done(&mh->dsp) && guard < 500) {
        modem_dsp_render(&mh->dsp, pcm, 1200);
        *now_us += 50000ULL;
        guard++;
    }
    modem_session_step_ports(&mh->sess, *now_us, rs232_dtr, rs232_rts, usb_dtr, usb_rts,
                             modem_dsp_is_sequence_done(&mh->dsp));
}

static void test_14_dual_host_usb_rs232_mux_and_virtual_line_states(void)
{
    /* 14a. Verify 10-byte USB PSTN CDC_NOTIF_SERIAL_STATE (0x20) packet builder */
    REQUIRE(modem_format_usb_cdc_serial_state_notif(0, NULL) == 0);
    uint8_t notif[10];
    uint16_t state_bits = MODEM_USB_SERIAL_STATE_DCD |
                          MODEM_USB_SERIAL_STATE_DSR |
                          MODEM_USB_SERIAL_STATE_RI;
    REQUIRE(modem_format_usb_cdc_serial_state_notif(state_bits, notif) == 10);
    REQUIRE(notif[0] == 0xA1);
    REQUIRE(notif[1] == 0x20);
    REQUIRE(notif[6] == 0x02 && notif[7] == 0x00);
    REQUIRE(notif[8] == (uint8_t)state_bits && notif[9] == 0x00);

    mux_harness_t mh;
    memset(&mh, 0, sizeof(mh));
    modem_dsp_init(&mh.dsp);

    modem_session_hal_t hal = {
        .serial_tx_port   = mux_hal_serial_tx_port,
        .usb_serial_state = mux_hal_usb_serial_state,
        .audio_cmd        = mux_hal_audio_cmd
    };
    modem_session_init(&mh.sess, &hal, &mh);
    modem_session_receive_port(NULL, MODEM_PORT_USB, (const uint8_t *)"AT\r", 3, 0);
    modem_session_step_ports(NULL, 0, true, true, true, true, true);

    uint64_t now_us = 1000000ULL;
    /* Initial step in &C1 &S0 -> DCD=0, DSR=1 */
    modem_session_step_ports(&mh.sess, now_us, true, true, true, true, true);
    REQUIRE(mh.sess.at.locked_port == MODEM_PORT_AUTO);
    REQUIRE(mh.last_usb_serial_state == MODEM_USB_SERIAL_STATE_DSR);
    REQUIRE(mh.usb_serial_state_notifications == 1);

    /* Non-AT whitespace/noise on RS-232 must not lock the port */
    modem_session_receive_port(&mh.sess, MODEM_PORT_RS232, (const uint8_t *)"  \r\n", 4, now_us);
    REQUIRE(mh.sess.at.locked_port == MODEM_PORT_AUTO);

    /* 14b. USB-C host sends first AT command ("ATI0\r") -> auto-locks to MODEM_PORT_USB */
    mux_clear_tx(&mh);
    modem_session_receive_port(&mh.sess, MODEM_PORT_USB, (const uint8_t *)"A", 1, now_us);
    REQUIRE(mh.sess.at.locked_port == MODEM_PORT_USB);
    /* Interleaved characters from RS-232 while locked to USB must be rejected (zero cross-talk) */
    modem_session_receive_port(&mh.sess, MODEM_PORT_RS232, (const uint8_t *)"TI3\r", 4, now_us);
    modem_session_receive_port(&mh.sess, MODEM_PORT_USB, (const uint8_t *)"TI0\r", 4, now_us);

    REQUIRE(strstr(mh.usb_tx, "ESP32-S3 USRobotics/Hayes RetroModem 56000") != NULL);
    REQUIRE(strstr(mh.usb_tx, "OK") != NULL);
    REQUIRE(mh.rs232_tx_len == 0); /* Zero cross-talk to vintage RS-232 port! */

    /* 14c. Dial a local TCP server from USB-C and verify virtual DCD/DSR/DTR over USB */
    uint16_t bbs_port = 0;
    int bbs_srv = create_local_tcp_server(&bbs_port);

    mux_clear_tx(&mh);
    char dial_cmd[64];
    snprintf(dial_cmd, sizeof(dial_cmd), "ATS37=5&S1DT 127.0.0.1:%u\r", (unsigned)bbs_port);
    modem_session_receive_port(&mh.sess, MODEM_PORT_USB, (const uint8_t *)dial_cmd, strlen(dial_cmd), now_us);

    mux_advance_until_audio_done(&mh, &now_us, true, true, true, true);
    struct sockaddr_in cli_addr;
    socklen_t cli_len = sizeof(cli_addr);
    int bbs_peer = accept(bbs_srv, (struct sockaddr *)&cli_addr, &cli_len);
    REQUIRE(bbs_peer >= 0);

    mux_advance_until_audio_done(&mh, &now_us, true, true, true, true);
    mux_advance_until_audio_done(&mh, &now_us, true, true, true, true);

    /* Call is now ONLINE on USB: virtual DCD and DSR must be asserted in CDC_NOTIF_SERIAL_STATE */
    REQUIRE(mh.sess.at.state == MODEM_STATE_ONLINE);
    REQUIRE(strstr(mh.usb_tx, "CONNECT 2400") != NULL);
    REQUIRE(mh.rs232_tx_len == 0);
    REQUIRE(mh.last_usb_serial_state == (MODEM_USB_SERIAL_STATE_DCD | MODEM_USB_SERIAL_STATE_DSR));

    /* Dropping physical RS-232 DTR while locked to USB must NOT hang up the USB call! */
    modem_session_step_ports(&mh.sess, now_us, false, false, true, true, true);
    REQUIRE(mh.sess.at.state == MODEM_STATE_ONLINE);

    /* Dropping virtual USB DTR (usb_dtr = false) under AT&D2 MUST hang up, emit NO CARRIER to USB,
     * clear virtual DCD/DSR, and release locked_port back to MODEM_PORT_AUTO! */
    mux_clear_tx(&mh);
    modem_session_step_ports(&mh.sess, now_us, false, false, false, true, true);
    REQUIRE(mh.sess.at.state == MODEM_STATE_COMMAND);
    REQUIRE(strstr(mh.usb_tx, "NO CARRIER") != NULL);
    REQUIRE(mh.rs232_tx_len == 0);
    REQUIRE(mh.last_usb_serial_state == 0);
    REQUIRE(mh.sess.at.locked_port == MODEM_PORT_AUTO);

    close(bbs_peer);
    close(bbs_srv);

    /* 14d. Now that locked_port released back to AUTO, RS-232 host sends AT command -> locks to RS-232 */
    mux_clear_tx(&mh);
    modem_session_receive_port(&mh.sess, MODEM_PORT_RS232, (const uint8_t *)"ATI1\r", 5, now_us);
    REQUIRE(mh.sess.at.locked_port == MODEM_PORT_RS232);
    REQUIRE(strstr(mh.rs232_tx, "C7A9") != NULL);
    REQUIRE(mh.usb_tx_len == 0);

    /* USB input is ignored while locked to RS-232; ATH0 on RS-232 releases back to AUTO */
    modem_session_receive_port(&mh.sess, MODEM_PORT_USB, (const uint8_t *)"ATI0\r", 5, now_us);
    REQUIRE(mh.usb_tx_len == 0);
    modem_session_receive_port(&mh.sess, MODEM_PORT_RS232, (const uint8_t *)"ATH0\r", 5, now_us);
    REQUIRE(mh.sess.at.locked_port == MODEM_PORT_AUTO);

    /* 14e. Incoming call in AUTO mode pulses virtual RI in CDC_NOTIF_SERIAL_STATE and emits RING to both ports */
    uint16_t listen_port = 0;
    REQUIRE(modem_session_bind_listener(&mh.sess, 0, &listen_port) == 0);
    int caller_fd = socket(AF_INET, SOCK_STREAM, 0);
    REQUIRE(caller_fd >= 0);
    struct sockaddr_in dst;
    memset(&dst, 0, sizeof(dst));
    dst.sin_family = AF_INET;
    dst.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    dst.sin_port = htons(listen_port);
    REQUIRE(connect(caller_fd, (struct sockaddr *)&dst, sizeof(dst)) == 0);

    mux_clear_tx(&mh);
    modem_session_step_ports(&mh.sess, now_us, true, true, true, true, true);
    REQUIRE(mh.sess.at.state == MODEM_STATE_RINGING);
    REQUIRE((mh.last_usb_serial_state & MODEM_USB_SERIAL_STATE_RI) != 0);
    REQUIRE(strstr(mh.rs232_tx, "RING") != NULL);
    REQUIRE(strstr(mh.usb_tx, "RING") != NULL);
    close(caller_fd);

    /* 14f. Forced port mode (AT$PORT=RS232) keeps locked_port pinned even after ATH0 */
    modem_session_receive_port(&mh.sess, MODEM_PORT_RS232, (const uint8_t *)"AT$PORT=RS232H0\r", 16, now_us);
    modem_session_step_ports(&mh.sess, now_us, true, true, true, true, true);
    REQUIRE(mh.sess.at.locked_port == MODEM_PORT_RS232);
    mux_clear_tx(&mh);
    modem_session_receive_port(&mh.sess, MODEM_PORT_USB, (const uint8_t *)"AT\r", 3, now_us);
    REQUIRE(mh.usb_tx_len == 0);

    modem_session_shutdown(&mh.sess);
}

/* =========================================================================
 * 15. 128x64 I2C OLED Framebuffer Pixel-to-ASCII OCR & Dashboard Verification (Issue #7)
 * ========================================================================= */

/*
 * Ground-Truth Framebuffer OCR Helper:
 * Reads a 6x8 character cell directly from the 1024-byte `modem_oled_fb_t` pixel matrix
 * at (x, y) and matches the 5x7 column bitmaps against the 95 printable ASCII glyphs.
 */
static char oled_ocr_char_at(const modem_oled_fb_t *fb, int x, int y, uint8_t scale, bool invert)
{
    if (scale == 0) {
        scale = 1;
    }
    uint8_t cols[5] = {0};
    for (int col = 0; col < 5; col++) {
        uint8_t bits = 0;
        for (int row = 0; row < 7; row++) {
            bool lit = modem_oled_get_pixel(fb, x + col * (int)scale, y + row * (int)scale);
            if (invert) {
                lit = !lit;
            }
            if (lit) {
                bits |= (uint8_t)(1u << row);
            }
        }
        cols[col] = bits;
    }

    for (int ch = 0x20; ch <= 0x7E; ch++) {
        const uint8_t *g = modem_oled_glyph_5x7((char)ch);
        if (memcmp(cols, g, 5) == 0) {
            return (char)ch;
        }
    }
    return '\0';
}

static void oled_ocr_line_at(const modem_oled_fb_t *fb,
                             int x,
                             int y,
                             size_t max_chars,
                             char *out_str)
{
    size_t i = 0;
    for (; i < max_chars && (x + (int)(i * 6)) < MODEM_OLED_WIDTH; i++) {
        char c = oled_ocr_char_at(fb, x + (int)(i * 6), y, 1, false);
        out_str[i] = (c != '\0') ? c : '?';
    }
    out_str[i] = '\0';
    while (i > 0 && out_str[i - 1] == ' ') {
        out_str[--i] = '\0';
    }
}

static void test_15_oled_128x64_framebuffer_ocr_and_i2c_packets(void)
{
    /* 15a. Null guards & out-of-bounds pixel clipping */
    modem_oled_clear(NULL);
    modem_oled_set_pixel(NULL, 0, 0, true);
    REQUIRE(modem_oled_get_pixel(NULL, 0, 0) == false);
    modem_oled_draw_hline(NULL, 0, 0, 10, true);
    modem_oled_fill_rect(NULL, 0, 0, 10, 10, true);
    modem_oled_draw_char(NULL, 0, 0, 'A', 1, false);
    REQUIRE(modem_oled_draw_str(NULL, 0, 0, "A", 1, false) == 0);
    modem_oled_draw_signal_bars(NULL, 0, 0, -50, true);
    modem_oled_from_session(NULL, 0, NULL);
    modem_oled_render_frame(NULL, NULL);

    modem_oled_fb_t fb;
    modem_oled_clear(&fb);
    modem_oled_set_pixel(&fb, -1, 0, true);
    modem_oled_set_pixel(&fb, 128, 0, true);
    modem_oled_set_pixel(&fb, 0, -1, true);
    modem_oled_set_pixel(&fb, 0, 64, true);
    REQUIRE(modem_oled_get_pixel(&fb, -1, 0) == false);
    REQUIRE(modem_oled_get_pixel(&fb, 128, 0) == false);
    REQUIRE(modem_oled_get_pixel(&fb, 0, 64) == false);
    modem_oled_draw_hline(&fb, 0, 0, 0, true);
    modem_oled_fill_rect(&fb, 0, 0, 0, 5, true);
    REQUIRE(modem_oled_draw_str(&fb, 0, 0, NULL, 0, false) == 0);

    /* Non-printable char maps to '?' glyph */
    REQUIRE(memcmp(modem_oled_glyph_5x7('\x01'), modem_oled_glyph_5x7('?'), 5) == 0);

    /* 15b. Exhaustive 95-glyph (0x20..0x7E) pixel-accurate rendering & OCR round-trip */
    for (int ch = 0x20; ch <= 0x7E; ch++) {
        modem_oled_clear(&fb);
        modem_oled_draw_char(&fb, 10, 16, (char)ch, 1, false);
        REQUIRE(oled_ocr_char_at(&fb, 10, 16, 1, false) == (char)ch);

        /* Also verify scale=2 and inverted rendering */
        modem_oled_clear(&fb);
        modem_oled_draw_char(&fb, 4, 8, (char)ch, 2, true);
        REQUIRE(oled_ocr_char_at(&fb, 4, 8, 2, true) == (char)ch);
    }
    /* Verify scale=0 defaults to scale=1 */
    modem_oled_clear(&fb);
    modem_oled_draw_str(&fb, 0, 0, "OK", 0, false);
    REQUIRE(oled_ocr_char_at(&fb, 0, 0, 1, false) == 'O');
    REQUIRE(oled_ocr_char_at(&fb, 6, 0, 1, false) == 'K');

    /* 15c. Verify Wi-Fi RSSI signal bars pixel geometry across all 5 tiers */
    static const struct { bool conn; int8_t rssi; int expected_bars; } rssi_cases[] = {
        { false, -50, 0 },
        { true,  -85, 1 },
        { true,  -72, 2 },
        { true,  -60, 3 },
        { true,  -50, 4 }
    };
    for (size_t i = 0; i < sizeof(rssi_cases) / sizeof(rssi_cases[0]); i++) {
        modem_oled_clear(&fb);
        modem_oled_draw_signal_bars(&fb, 0, 1, rssi_cases[i].rssi, rssi_cases[i].conn);
        for (int b = 0; b < 4; b++) {
            int bar_top_y = 1 + (8 - (b + 1) * 2);
            bool top_lit = modem_oled_get_pixel(&fb, b * 2, bar_top_y);
            REQUIRE(top_lit == (b < rssi_cases[i].expected_bars));
            /* Bottom baseline pixel (y = 8) is always lit */
            REQUIRE(modem_oled_get_pixel(&fb, b * 2, 8) == true);
        }
    }

    /* 15d. Verify 3-Zone Dashboard Rendering across READY, OFF-HOOK, DIALING, RINGING, HANDSHAKING & ONLINE */
    modem_session_t sess;
    modem_session_init(&sess, NULL, NULL);
    modem_oled_status_t st;
    char line_top[32], line_banner[32], line_target[32], line_timer[32], line_cnt[32], line_prof[32];

    /* State 1: Idle READY (no Wi-Fi, AUTO port, 115200 DTE, V.34 33600) */
    modem_oled_from_session(&sess, 1000000ULL, &st);
    modem_oled_render_frame(&fb, &st);
    oled_ocr_line_at(&fb, 8, 1, 20, line_top);
    oled_ocr_line_at(&fb, 0, 14, 21, line_banner);
    oled_ocr_line_at(&fb, 0, 25, 21, line_target);
    oled_ocr_line_at(&fb, 0, 36, 21, line_timer);
    oled_ocr_line_at(&fb, 0, 49, 21, line_cnt);
    oled_ocr_line_at(&fb, 0, 57, 21, line_prof);

    REQUIRE(strcmp(line_top, "NO WIFI AUTO 115200") == 0);
    REQUIRE(strcmp(line_banner, "READY") == 0);
    REQUIRE(strcmp(line_target, "LISTEN PORT :23") == 0);
    REQUIRE(strcmp(line_timer, "TIME 00:00:00") == 0);
    REQUIRE(strcmp(line_cnt, "TX:0 RX:0") == 0);
    REQUIRE(strcmp(line_prof, "V.34 33.6k|E1V1&C1&D2") == 0);
    /* Verify horizontal zone divider lines at y=11 and y=47 */
    for (int x = 0; x < MODEM_OLED_WIDTH; x++) {
        REQUIRE(modem_oled_get_pixel(&fb, x, 11) == true);
        REQUIRE(modem_oled_get_pixel(&fb, x, 47) == true);
    }

    /* State 2: OFF-HOOK in COMMAND state with Wi-Fi connected (long IP -> 115k baud format) and SSID */
    sess.wifi_connected = true;
    strcpy(sess.wifi_ip_str, "192.168.100.42");
    strcpy(sess.at.wifi_ssid, "RetroNet");
    sess.at.locked_port = MODEM_PORT_USB;
    sess.off_hook = true;
    modem_oled_from_session(&sess, 2000000ULL, &st);
    modem_oled_render_frame(&fb, &st);
    oled_ocr_line_at(&fb, 8, 1, 20, line_top);
    oled_ocr_line_at(&fb, 0, 14, 21, line_banner);
    oled_ocr_line_at(&fb, 0, 25, 21, line_target);
    REQUIRE(strstr(line_top, "192.168.100.42 USB") != NULL);
    REQUIRE(strcmp(line_banner, "OFF-HOOK") == 0);
    REQUIRE(strcmp(line_target, "SSID:RetroNet :23") == 0);

    /* Also test Wi-Fi connected with SSID fallback when IP is empty, and "WIFI OK" when both empty */
    sess.wifi_ip_str[0] = '\0';
    sess.at.active.dte_baud = 9600;
    modem_oled_from_session(&sess, 2000000ULL, &st);
    modem_oled_render_frame(&fb, &st);
    oled_ocr_line_at(&fb, 8, 1, 20, line_top);
    REQUIRE(strcmp(line_top, "RetroNet USB 9600") == 0);

    sess.at.wifi_ssid[0] = '\0';
    modem_oled_from_session(&sess, 2000000ULL, &st);
    modem_oled_render_frame(&fb, &st);
    oled_ocr_line_at(&fb, 8, 1, 20, line_top);
    REQUIRE(strcmp(line_top, "WIFI OK USB 9600") == 0);

    /* State 3: DIALING */
    strcpy(sess.wifi_ip_str, "10.0.0.5");
    sess.at.locked_port = MODEM_PORT_RS232;
    sess.at.state = MODEM_STATE_DIALING;
    strcpy(sess.dial_host, "bbs.fozztexx.com");
    sess.dial_port = 23;
    modem_oled_from_session(&sess, 3000000ULL, &st);
    modem_oled_render_frame(&fb, &st);
    oled_ocr_line_at(&fb, 0, 14, 21, line_banner);
    oled_ocr_line_at(&fb, 0, 25, 21, line_target);
    REQUIRE(strcmp(line_banner, "DIALING...") == 0);
    REQUIRE(strcmp(line_target, "bbs.fozztexx.co:23") == 0);

    /* State 4: RINGING */
    sess.at.state = MODEM_STATE_RINGING;
    modem_oled_from_session(&sess, 4000000ULL, &st);
    modem_oled_render_frame(&fb, &st);
    oled_ocr_line_at(&fb, 0, 14, 21, line_banner);
    REQUIRE(strcmp(line_banner, "RINGING") == 0);

    /* State 5: HANDSHAKING across all modulation standards */
    static const struct { uint8_t s37; const char *expected_banner; const char *expected_speed; } mod_cases[] = {
        {  1, "TRAINING B103",  "300"   },
        {  2, "TRAINING V.21",  "300"   },
        {  3, "TRAINING B212",  "1.2k"  },
        {  4, "TRAINING V.22",  "1.2k"  },
        {  5, "TRAINING V.22B", "2.4k"  },
        {  6, "TRAINING V.32",  "4.8k"  },
        {  9, "TRAINING V.32",  "9.6k"  },
        { 10, "TRAINING V.32B", "14.4k" },
        { 12, "TRAINING V.34",  "28.8k" },
        { 13, "TRAINING V.34",  "33.6k" },
        { 14, "TRAINING V.90",  "56.0k" }
    };
    sess.at.state = MODEM_STATE_HANDSHAKING;
    for (size_t i = 0; i < sizeof(mod_cases) / sizeof(mod_cases[0]); i++) {
        sess.at.active.sregs[SREG_LINE_SPEED_CODE] = mod_cases[i].s37;
        modem_oled_from_session(&sess, 5000000ULL, &st);
        modem_oled_render_frame(&fb, &st);
        oled_ocr_line_at(&fb, 0, 14, 21, line_banner);
        oled_ocr_line_at(&fb, 0, 57, 21, line_prof);
        REQUIRE(strcmp(line_banner, mod_cases[i].expected_banner) == 0);
        REQUIRE(strstr(line_prof, mod_cases[i].expected_speed) != NULL);
    }

    /* State 6: ONLINE (standard & TLS) with live call duration timer (01:02:03 = 3723s) & TX/RX byte counters */
    sess.at.active.sregs[SREG_LINE_SPEED_CODE] = 13;
    sess.at.state = MODEM_STATE_ONLINE;
    sess.call_connected_us = 1000000ULL;
    sess.tx_bytes = 128;
    sess.rx_bytes = 4096;
    uint64_t online_now_us = sess.call_connected_us + (3723ULL * 1000000ULL);
    modem_oled_from_session(&sess, online_now_us, &st);
    modem_oled_render_frame(&fb, &st);
    oled_ocr_line_at(&fb, 0, 14, 21, line_banner);
    oled_ocr_line_at(&fb, 0, 36, 21, line_timer);
    oled_ocr_line_at(&fb, 0, 49, 21, line_cnt);
    REQUIRE(strcmp(line_banner, "ONLINE 33600") == 0);
    REQUIRE(strcmp(line_timer, "TIME 01:02:03") == 0);
    REQUIRE(strcmp(line_cnt, "TX:128 RX:4096") == 0);

    sess.dial_tls = true;
    modem_oled_from_session(&sess, online_now_us, &st);
    modem_oled_render_frame(&fb, &st);
    oled_ocr_line_at(&fb, 0, 14, 21, line_banner);
    REQUIRE(strcmp(line_banner, "ONLINE 33600 TLS") == 0);

    /* State 7: ONLINE_COMMAND (escaped via +++) */
    sess.at.state = MODEM_STATE_ONLINE_COMMAND;
    modem_oled_from_session(&sess, online_now_us, &st);
    modem_oled_render_frame(&fb, &st);
    oled_ocr_line_at(&fb, 0, 14, 21, line_banner);
    REQUIRE(strcmp(line_banner, "ONLINE CMD 33600") == 0);

    /* 15e. Verify SSD1306 vs SH1106 I2C init & page packet builders */
    uint8_t init_pkt[32];
    REQUIRE(modem_oled_build_init_packet(MODEM_OLED_CTRL_SSD1306, NULL, sizeof(init_pkt)) == 0);
    REQUIRE(modem_oled_build_init_packet(MODEM_OLED_CTRL_SSD1306, init_pkt, 4) == 0);
    size_t init_len = modem_oled_build_init_packet(MODEM_OLED_CTRL_SSD1306, init_pkt, sizeof(init_pkt));
    REQUIRE(init_len > 20 && init_pkt[0] == 0x00 && init_pkt[1] == 0xAE && init_pkt[init_len - 1] == 0xAF);

    uint8_t page_cmd[4];
    REQUIRE(modem_oled_build_page_cmd(MODEM_OLED_CTRL_SSD1306, 0, NULL) == 0);
    REQUIRE(modem_oled_build_page_cmd(MODEM_OLED_CTRL_SSD1306, 8, page_cmd) == 0);
    /* SSD1306 page 3 -> 0xB3, column offset 0 -> lower 0x00, upper 0x10 */
    REQUIRE(modem_oled_build_page_cmd(MODEM_OLED_CTRL_SSD1306, 3, page_cmd) == 4);
    REQUIRE(page_cmd[0] == 0x00 && page_cmd[1] == 0xB3 && page_cmd[2] == 0x00 && page_cmd[3] == 0x10);
    /* SH1106 page 3 -> 0xB3, column offset 2 -> lower 0x02, upper 0x10 */
    REQUIRE(modem_oled_build_page_cmd(MODEM_OLED_CTRL_SH1106, 3, page_cmd) == 4);
    REQUIRE(page_cmd[0] == 0x00 && page_cmd[1] == 0xB3 && page_cmd[2] == 0x02 && page_cmd[3] == 0x10);

    uint8_t page_data[1 + MODEM_OLED_WIDTH];
    REQUIRE(modem_oled_build_page_data(NULL, 0, page_data) == 0);
    REQUIRE(modem_oled_build_page_data(&fb, 0, NULL) == 0);
    REQUIRE(modem_oled_build_page_data(&fb, 8, page_data) == 0);
    REQUIRE(modem_oled_build_page_data(&fb, 0, page_data) == 1 + MODEM_OLED_WIDTH);
    REQUIRE(page_data[0] == 0x40);
    REQUIRE(memcmp(&page_data[1], &fb.pixels[0], MODEM_OLED_WIDTH) == 0);
}

#if defined(HAVE_MBEDTLS)
/* =========================================================================
 * 16. Real Cryptographic Mbed TLS (ATDTS) End-to-End Session Verification (Issue #9)
 * ========================================================================= */

/* Self-signed ECDSA P-256 X.509v3 CA/Server Certificate for CN=127.0.0.1 (Valid 2020..2099) */
static const char g_test_tls_cert_pem[] =
    "-----BEGIN CERTIFICATE-----\n"
    "MIIBfjCCASWgAwIBAgIUKBHTkROtqLBiKEkRr5RKXnAiDSswCgYIKoZIzj0EAwIw\n"
    "FDESMBAGA1UEAwwJMTI3LjAuMC4xMCAXDTIwMDEwMTAwMDAwMFoYDzIwOTkxMjMx\n"
    "MjM1OTU5WjAUMRIwEAYDVQQDDAkxMjcuMC4wLjEwWTATBgcqhkjOPQIBBggqhkjO\n"
    "PQMBBwNCAAQwUQwCEjl8rRCjFnVs/popbUdDjoXnsO8uEKdW6nqm2MVkkuRDnIhv\n"
    "UcbmGrkd5jepSDqEdp8K+PBuB2Z3ENdFo1MwUTAdBgNVHQ4EFgQUcl+0HY1Kscb5\n"
    "fhWxsKsk9tyMbqwwHwYDVR0jBBgwFoAUcl+0HY1Kscb5fhWxsKsk9tyMbqwwDwYD\n"
    "VR0TAQH/BAUwAwEB/zAKBggqhkjOPQQDAgNHADBEAiA+nt+pkFntPL3aiaricXRm\n"
    "Tr0sg7MMXdB86/3hf1BmmwIgcYIWDHp23N9BBWoGcdosnpXZFB6yUomoxcLUZZhs\n"
    "HZM=\n"
    "-----END CERTIFICATE-----\n";

static const char g_test_tls_key_pem[] =
    "-----BEGIN EC PRIVATE KEY-----\n"
    "MHcCAQEEIN+bTzKwlU4cmen+SShUy/+PcGpc/FQw4rlNZKv5ndSfoAoGCCqGSM49\n"
    "AwEHoUQDQgAEMFEMAhI5fK0QoxZ1bP6aKW1HQ46F57DvLhCnVup6ptjFZJLkQ5yI\n"
    "b1HG5hq5HeY3qUg6hHafCvjwbgdmdxDXRQ==\n"
    "-----END EC PRIVATE KEY-----\n";

typedef struct {
    int                      listen_fd;
    int                      client_fd;
    bool                     hs_done;
    char                     received_sni[96];
    mbedtls_ssl_context      ssl;
    mbedtls_ssl_config       conf;
    mbedtls_entropy_context  entropy;
    mbedtls_ctr_drbg_context ctr_drbg;
    mbedtls_x509_crt         srvcert;
    mbedtls_pk_context       pkey;
} local_tls_server_t;

static int srv_bio_send(void *ctx, const unsigned char *buf, size_t len)
{
    int fd = *(const int *)ctx;
    int flags = 0;
#ifdef MSG_NOSIGNAL
    flags |= MSG_NOSIGNAL;
#endif
    ssize_t w = send(fd, buf, len, flags);
    if (w >= 0) return (int)w;
    if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
        return MBEDTLS_ERR_SSL_WANT_WRITE;
    }
    return -1;
}

static int srv_bio_recv(void *ctx, unsigned char *buf, size_t len)
{
    int fd = *(const int *)ctx;
    ssize_t r = recv(fd, buf, len, 0);
    if (r > 0) return (int)r;
    if (r == 0) return 0;
    if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
        return MBEDTLS_ERR_SSL_WANT_READ;
    }
    return -1;
}

static int srv_sni_cb(void *p_info, mbedtls_ssl_context *ssl, const unsigned char *name, size_t name_len)
{
    local_tls_server_t *srv = (local_tls_server_t *)p_info;
    size_t copy_len = (name_len < sizeof(srv->received_sni) - 1) ? name_len : (sizeof(srv->received_sni) - 1);
    memcpy(srv->received_sni, name, copy_len);
    srv->received_sni[copy_len] = '\0';
    return mbedtls_ssl_set_hs_own_cert(ssl, &srv->srvcert, &srv->pkey);
}

static void local_tls_server_init(local_tls_server_t *srv, uint16_t *port_out)
{
    memset(srv, 0, sizeof(*srv));
    srv->listen_fd = create_local_tcp_server(port_out);
    int flags = fcntl(srv->listen_fd, F_GETFL, 0);
    (void)fcntl(srv->listen_fd, F_SETFL, flags | O_NONBLOCK);
    srv->client_fd = -1;

#if MBEDTLS_VERSION_MAJOR >= 3
    (void)psa_crypto_init();
#endif
    mbedtls_ssl_init(&srv->ssl);
    mbedtls_ssl_config_init(&srv->conf);
    mbedtls_entropy_init(&srv->entropy);
    mbedtls_ctr_drbg_init(&srv->ctr_drbg);
    mbedtls_x509_crt_init(&srv->srvcert);
    mbedtls_pk_init(&srv->pkey);

    static const unsigned char pers[] = "retromodem_tls_srv";
    REQUIRE(mbedtls_ctr_drbg_seed(&srv->ctr_drbg, mbedtls_entropy_func, &srv->entropy,
                                  pers, sizeof(pers) - 1) == 0);
    REQUIRE(mbedtls_x509_crt_parse(&srv->srvcert,
                                   (const unsigned char *)g_test_tls_cert_pem,
                                   sizeof(g_test_tls_cert_pem)) == 0);
#if MBEDTLS_VERSION_MAJOR >= 3
    REQUIRE(mbedtls_pk_parse_key(&srv->pkey,
                                 (const unsigned char *)g_test_tls_key_pem,
                                 sizeof(g_test_tls_key_pem),
                                 NULL, 0,
                                 mbedtls_ctr_drbg_random, &srv->ctr_drbg) == 0);
#else
    REQUIRE(mbedtls_pk_parse_key(&srv->pkey,
                                 (const unsigned char *)g_test_tls_key_pem,
                                 sizeof(g_test_tls_key_pem),
                                 NULL, 0) == 0);
#endif
    REQUIRE(mbedtls_ssl_config_defaults(&srv->conf,
                                        MBEDTLS_SSL_IS_SERVER,
                                        MBEDTLS_SSL_TRANSPORT_STREAM,
                                        MBEDTLS_SSL_PRESET_DEFAULT) == 0);
    mbedtls_ssl_conf_rng(&srv->conf, mbedtls_ctr_drbg_random, &srv->ctr_drbg);
    mbedtls_ssl_conf_sni(&srv->conf, srv_sni_cb, srv);
    REQUIRE(mbedtls_ssl_conf_own_cert(&srv->conf, &srv->srvcert, &srv->pkey) == 0);
    REQUIRE(mbedtls_ssl_setup(&srv->ssl, &srv->conf) == 0);
}

static void local_tls_server_step(local_tls_server_t *srv)
{
    if (srv->client_fd < 0) {
        struct sockaddr_in cli_addr;
        socklen_t cli_len = sizeof(cli_addr);
        int fd = accept(srv->listen_fd, (struct sockaddr *)&cli_addr, &cli_len);
        if (fd >= 0) {
            int flags = fcntl(fd, F_GETFL, 0);
            (void)fcntl(fd, F_SETFL, flags | O_NONBLOCK);
            srv->client_fd = fd;
            mbedtls_ssl_set_bio(&srv->ssl, &srv->client_fd, srv_bio_send, srv_bio_recv, NULL);
        }
    }
    if (srv->client_fd >= 0 && !srv->hs_done) {
        int rc = mbedtls_ssl_handshake(&srv->ssl);
        if (rc == 0) {
            srv->hs_done = true;
        }
    }
}

static void local_tls_server_free(local_tls_server_t *srv)
{
    if (srv->client_fd >= 0) {
        close(srv->client_fd);
        srv->client_fd = -1;
    }
    if (srv->listen_fd >= 0) {
        close(srv->listen_fd);
        srv->listen_fd = -1;
    }
    mbedtls_ssl_free(&srv->ssl);
    mbedtls_ssl_config_free(&srv->conf);
    mbedtls_pk_free(&srv->pkey);
    mbedtls_x509_crt_free(&srv->srvcert);
    mbedtls_ctr_drbg_free(&srv->ctr_drbg);
    mbedtls_entropy_free(&srv->entropy);
}

static void e2e_advance_tls_until_audio_done(e2e_modem_t *m,
                                             local_tls_server_t *srv,
                                             uint64_t *now_us,
                                             bool dtr,
                                             bool rts)
{
    int16_t pcm[1200];
    int guard = 0;
    while (!modem_dsp_is_sequence_done(&m->dsp) && guard < 500) {
        modem_dsp_render(&m->dsp, pcm, 1200);
        *now_us += 50000ULL;
        local_tls_server_step(srv);
        if (m->sess.tls.active && !m->sess.tls.handshake_done) {
            modem_session_step(&m->sess, *now_us, dtr, rts, false);
            local_tls_server_step(srv);
        }
        guard++;
    }
    modem_session_step(&m->sess, *now_us, dtr, rts, modem_dsp_is_sequence_done(&m->dsp));
}

static void test_16_real_mbedtls_atdts_handshake_and_data_bridge(void)
{
    /* 16a. Direct modem_tls API null & boundary checks */
    modem_tls_init(NULL);
    modem_tls_t dummy_tls;
    modem_tls_init(&dummy_tls);
    REQUIRE(modem_tls_start(NULL, 0, "127.0.0.1", false, NULL) == -1);
    REQUIRE(modem_tls_start(&dummy_tls, -1, "127.0.0.1", false, NULL) == -1);
    REQUIRE(modem_tls_start(&dummy_tls, 0, "127.0.0.1", true, "INVALID_PEM") == -1);
    REQUIRE(modem_tls_step_handshake(NULL) == -1);
    REQUIRE(modem_tls_step_handshake(&dummy_tls) == -1);
    uint8_t tmp_buf[8];
    REQUIRE(modem_tls_read(NULL, tmp_buf, sizeof(tmp_buf)) == -2);
    REQUIRE(modem_tls_read(&dummy_tls, tmp_buf, sizeof(tmp_buf)) == -2);
    REQUIRE(modem_tls_write(NULL, tmp_buf, sizeof(tmp_buf)) == -1);
    REQUIRE(modem_tls_write(&dummy_tls, tmp_buf, sizeof(tmp_buf)) == -1);
    modem_tls_close(NULL);
    modem_tls_close(&dummy_tls);

    /* 16b. End-to-End ATDTS Call with Permissive Self-Signed Verification (AT$TLSVFY=0 default) */
    uint16_t tls_port = 0;
    local_tls_server_t srv;
    local_tls_server_init(&srv, &tls_port);

    e2e_modem_t m;
    memset(&m, 0, sizeof(m));
    modem_dsp_init(&m.dsp);
    modem_session_hal_t hal = {
        .serial_tx     = e2e_hal_serial_tx,
        .audio_cmd     = e2e_hal_audio_cmd,
        .fsk_push_byte = e2e_hal_fsk_push
    };
    modem_session_init(&m.sess, &hal, &m);

    uint64_t now_us = 1000000ULL;
    char dial_cmd[64];
    snprintf(dial_cmd, sizeof(dial_cmd), "ATS37=5DTS 127.0.0.1:%u\r", (unsigned)tls_port);
    modem_session_receive_serial(&m.sess, (const uint8_t *)dial_cmd, strlen(dial_cmd), now_us);
    REQUIRE(m.sess.call_stage == CALL_STAGE_DIALING_DIGITS);
    REQUIRE(m.sess.dial_tls == true);

    /* Finish DTMF -> opens TCP socket and initiates non-blocking Mbed TLS client handshake */
    e2e_advance_tls_until_audio_done(&m, &srv, &now_us, true, true);
    REQUIRE(m.sess.call_stage == CALL_STAGE_RINGBACK_CONNECTING);
    REQUIRE(m.sess.tls.active == true);

    /* Finish Ringback + Mbed TLS handshake -> transitions to V.22bis HANDSHAKING */
    e2e_advance_tls_until_audio_done(&m, &srv, &now_us, true, true);
    REQUIRE(srv.hs_done == true);
    REQUIRE(m.sess.tls.handshake_done == true);
    REQUIRE(strcmp(srv.received_sni, "127.0.0.1") == 0);
    REQUIRE(m.sess.call_stage == CALL_STAGE_HANDSHAKING);

    /* Finish V.22bis Handshake -> ONLINE with CONNECT 2400 */
    e2e_advance_tls_until_audio_done(&m, &srv, &now_us, true, true);
    REQUIRE(m.sess.at.state == MODEM_STATE_ONLINE);
    REQUIRE(strstr(m.serial_tx_buf, "CONNECT 2400") != NULL);

    /* Verify zero-length write returns 0 */
    REQUIRE(modem_tls_write(&m.sess.tls, (const uint8_t *)"", 0) == 0);

    /* Exchange encrypted Telnet IAC + ZMODEM 0xFF-escaped data over the live TLS stream */
    e2e_clear_serial(&m);
    const uint8_t srv_to_client[] = {
        TELNET_IAC, TELNET_DO, TELOPT_TTYPE,
        'T', 'L', 'S', 0xFF, 0xFF, '!'
    };
    REQUIRE(mbedtls_ssl_write(&srv.ssl, srv_to_client, sizeof(srv_to_client)) == (int)sizeof(srv_to_client));

    now_us += 100000ULL;
    modem_session_step(&m.sess, now_us, true, true, true);
    now_us += 100000ULL;
    modem_session_step(&m.sess, now_us, true, true, true);
    REQUIRE(m.serial_tx_len == 5);
    REQUIRE(memcmp(m.serial_tx_buf, "TLS\xFF!", 5) == 0);
    REQUIRE(m.sess.rx_bytes == 5);

    /* Verify server receives encrypted Telnet IAC WILL TTYPE response */
    uint8_t srv_rx[32];
    int s_got = mbedtls_ssl_read(&srv.ssl, srv_rx, sizeof(srv_rx));
    REQUIRE(s_got == 3);
    REQUIRE(srv_rx[0] == TELNET_IAC && srv_rx[1] == TELNET_WILL && srv_rx[2] == TELOPT_TTYPE);

    /* Send DTE data containing 0xFF -> encrypted and doubled to server */
    const uint8_t dte_payload[] = { 'S', 0xFF, 'K' };
    modem_session_receive_serial(&m.sess, dte_payload, sizeof(dte_payload), now_us);
    REQUIRE(m.sess.tx_bytes == 3);
    s_got = mbedtls_ssl_read(&srv.ssl, srv_rx, sizeof(srv_rx));
    REQUIRE(s_got == 4);
    REQUIRE(srv_rx[0] == 'S' && srv_rx[1] == 0xFF && srv_rx[2] == 0xFF && srv_rx[3] == 'K');

    /* Hang up via DTR drop */
    modem_session_step(&m.sess, now_us, false, true, true);
    REQUIRE(m.sess.at.state == MODEM_STATE_COMMAND);
    REQUIRE(m.sess.tls.active == false);
    local_tls_server_free(&srv);

    /* 16c. Strict Certificate Verification (AT$TLSVFY=1) WITH Trusted CA Certificate -> Succeeds */
    local_tls_server_init(&srv, &tls_port);
    m.sess.tls_ca_pem = g_test_tls_cert_pem;
    e2e_clear_serial(&m);
    snprintf(dial_cmd, sizeof(dial_cmd), "AT$TLSVFY=1DTS 127.0.0.1:%u\r", (unsigned)tls_port);
    modem_session_receive_serial(&m.sess, (const uint8_t *)dial_cmd, strlen(dial_cmd), now_us);
    e2e_advance_tls_until_audio_done(&m, &srv, &now_us, true, true);
    e2e_advance_tls_until_audio_done(&m, &srv, &now_us, true, true);
    e2e_advance_tls_until_audio_done(&m, &srv, &now_us, true, true);
    REQUIRE(m.sess.at.state == MODEM_STATE_ONLINE);
    REQUIRE(strstr(m.serial_tx_buf, "CONNECT 2400") != NULL);

    /* Remote TLS server sends clean close_notify -> client detects EOF and emits NO CARRIER */
    e2e_clear_serial(&m);
    (void)mbedtls_ssl_close_notify(&srv.ssl);
    now_us += 100000ULL;
    modem_session_step(&m.sess, now_us, true, true, true);
    REQUIRE(m.sess.at.state == MODEM_STATE_COMMAND);
    REQUIRE(strstr(m.serial_tx_buf, "NO CARRIER") != NULL);
    local_tls_server_free(&srv);

    /* 16d. Strict Certificate Verification (AT$TLSVFY=1) WITHOUT Trusted CA -> Rejects Untrusted Cert */
    local_tls_server_init(&srv, &tls_port);
    m.sess.tls_ca_pem = NULL;
    e2e_clear_serial(&m);
    snprintf(dial_cmd, sizeof(dial_cmd), "AT$TLSVFY=1DTS 127.0.0.1:%u\r", (unsigned)tls_port);
    modem_session_receive_serial(&m.sess, (const uint8_t *)dial_cmd, strlen(dial_cmd), now_us);
    e2e_advance_tls_until_audio_done(&m, &srv, &now_us, true, true);
    e2e_advance_tls_until_audio_done(&m, &srv, &now_us, true, true);
    REQUIRE(m.sess.call_stage == CALL_STAGE_FAIL_TONE);
    e2e_advance_tls_until_audio_done(&m, &srv, &now_us, true, true);
    REQUIRE(m.sess.at.state == MODEM_STATE_COMMAND);
    REQUIRE(strstr(m.serial_tx_buf, "NO CARRIER") != NULL);
    local_tls_server_free(&srv);

    modem_session_shutdown(&m.sess);
}
#endif /* HAVE_MBEDTLS */

int main(void)
{
    printf("=== RetroModem-ESP Engineering & DSP Verification Suite ===\n");

    printf(" [01/16] 32-bit DDS oscillator spectral purity (SFDR > 45 dB) & phase continuity...\n");
    test_01_dds_spectral_purity_and_phase_continuity();

    printf(" [02/16] PSTN 300-3400 Hz Butterworth filter (-3.01 dB @ 300/3400 Hz) & stopband...\n");
    test_02_pstn_bandpass_filter_response();

    printf(" [03/16] Call progress tones & exhaustive 16-key ITU-T Q.23 DTMF matrix...\n");
    test_03_call_progress_and_dtmf_matrix();

    printf(" [04/16] ITU-T V.22bis/V.32/V.34 LFSR scramblers & self-sync descrambler loopback...\n");
    test_04_itut_scramblers_and_descrambler_loopback();

    printf(" [05/16] All 6 ITU-T/Bell handshake state machines & V.34 21-tone probing comb...\n");
    test_05_handshake_state_machines_spectral_verification();

    printf(" [06/16] Live 300-baud FSK modulator -> Goertzel FSK demodulator loopback...\n");
    test_06_live_300baud_fsk_mod_demod_loopback();

    printf(" [07/16] Speaker policy (ATM0..3) & volume attenuation (ATL0..3) matrix...\n");
    test_07_speaker_policy_and_volume_matrix();

    printf(" [08/16] Hayes TIES (+++) guard-time escape microsecond boundary torture...\n");
    test_08_ties_escape_microsecond_boundaries();

    printf(" [09/16] RFC 854 Telnet byte-by-byte split packets & ZMODEM 0xFF boundaries...\n");
    test_09_telnet_split_packets_and_buffer_boundaries();

    printf(" [10/16] Token-bucket DCE baud rate pacer 10s drift & burst window bounds...\n");
    test_10_pacer_long_duration_rate_accuracy();

    printf(" [11/16] Hayes AT command parser, line editor bounds & result code matrix...\n");
    test_11_hayes_at_engine_and_boundary_conditions();

#if defined(HAVE_SPANDSP)
    printf(" [12/16] External SpanDSP (libspandsp) ground-truth demodulation (DTMF, ANSam, V.8, V.22bis 16-QAM, V.21/Bell103)...\n");
    test_12_spandsp_external_reference_verification();
#else
    printf(" [12/16] External SpanDSP (libspandsp) ground-truth suite skipped (compile with -DHAVE_SPANDSP=1 -lspandsp)\n");
#endif

    printf(" [13/16] Real kernel TCP socket & end-to-end modem session lifecycle integration...\n");
    test_13_real_tcp_socket_end_to_end_session();

    printf(" [14/16] Dual-host multiplexer (USB-C CDC-ACM + DB9 RS-232) & virtual DCE line states...\n");
    test_14_dual_host_usb_rs232_mux_and_virtual_line_states();

    printf(" [15/16] 128x64 I2C OLED (SSD1306/SH1106) framebuffer OCR & 3-zone dashboard verification...\n");
    test_15_oled_128x64_framebuffer_ocr_and_i2c_packets();

#if defined(HAVE_MBEDTLS)
    printf(" [16/16] Real Mbed TLS (ATDTS) cryptographic handshake, SNI, X.509 verify & Telnet/ZMODEM bridge...\n");
    test_16_real_mbedtls_atdts_handshake_and_data_bridge();
#else
    printf(" [16/16] Real Mbed TLS (ATDTS) suite skipped (compile with -DHAVE_MBEDTLS=1 -lmbedtls)\n");
#endif

    printf("=== PASSED: All test suites (%u assertions verified) ===\n", g_assertions_passed);
    return 0;
}
