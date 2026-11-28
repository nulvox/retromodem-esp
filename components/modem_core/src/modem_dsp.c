#include "modem_dsp.h"
#include <string.h>
#include <ctype.h>

/*
 * 64-entry Quarter-Wave Sine Table (Q15: 0..32767)
 * Covers [0, pi/2] inclusive (65 points for clean linear interpolation).
 */
static const int16_t k_quarter_sine_q15[65] = {
        0,   804,  1608,  2410,  3212,  4011,  4808,  5602,
     6393,  7179,  7962,  8739,  9512, 10278, 11039, 11793,
    12539, 13279, 14010, 14732, 15446, 16151, 16846, 17530,
    18204, 18868, 19519, 20159, 20787, 21403, 22005, 22594,
    23170, 23731, 24279, 24811, 25329, 25832, 26319, 26790,
    27245, 27683, 28105, 28510, 28898, 29268, 29621, 29956,
    30273, 30571, 30852, 31113, 31356, 31580, 31785, 31971,
    32137, 32285, 32412, 32521, 32609, 32678, 32728, 32757,
    32767
};

/* V.34 Phase 2 L1/L2 Probing Comb (21 frequencies from 150 Hz to 3750 Hz) */
static const uint16_t k_v34_comb_freqs_hz[21] = {
     150,  300,  450,  600,  750, 1050, 1350,
    1500, 1650, 1950, 2100, 2250, 2550, 2700,
    2850, 3000, 3150, 3300, 3450, 3600, 3750
};

/*
 * ITU-T V.22bis Table 1 / V.32 16-QAM Constellation (scaled to Q14: 1 unit = 6000)
 * Organized by quadrant (0..3) x intra-quadrant position (0..3)
 */
static const int16_t k_v22bis_constellation_i[16] = {
     6000,  18000,   6000,  18000,   /* Quadrant 0 (00) */
    -6000,  -6000, -18000, -18000,   /* Quadrant 1 (01) */
    -6000, -18000,  -6000, -18000,   /* Quadrant 2 (10) */
     6000,   6000,  18000,  18000    /* Quadrant 3 (11) */
};

static const int16_t k_v22bis_constellation_q[16] = {
     6000,   6000,  18000,  18000,   /* Quadrant 0 (00) */
     6000,  18000,   6000,  18000,   /* Quadrant 1 (01) */
    -6000,  -6000, -18000, -18000,   /* Quadrant 2 (10) */
    -6000, -18000,  -6000, -18000    /* Quadrant 3 (11) */
};

/* ITU-T V.22bis Table 1 Differential Quadrant Phase Change: 00->+90(1), 01->0(0), 10->+180(2), 11->+270(3) */
static const uint8_t k_v22bis_phase_steps[4] = { 1, 0, 2, 3 };

/*
 * ITU-T Recommendation V.8 Section 7.2 Call Menu (CM) / Joint Menu (JM) Octets:
 *   Octet 0: 0xE0 (CM/JM Sync Octet)
 *   Octet 1: 0xC1 (Call Function = V-series modem data [6 << 5] | Tag 0x01)
 *   Octet 2: 0x65 (Modulation 0  = V.34 duplex [0x40] | V.90 [0x20] | Tag 0x05)
 *   Octet 3: 0x13 (Modulation 1  = Extension [0x10] | V.22bis [0x02] | V.32bis [0x01])
 *   Octet 4: 0x2A (Protocols     = V.42 LAPM [1 << 5] | Tag 0x0A)
 * Preceded by 10 preamble ONEs (total 60 bits per frame: 10 preamble + 5 x 10-bit 8N1 octets).
 */
static const uint8_t k_v8_cm_jm_octets[5] = { 0xE0, 0xC1, 0x65, 0x13, 0x2A };

static uint8_t v8_get_cm_jm_bit(uint32_t bit_index)
{
    uint32_t pos = bit_index % 60u;
    if (pos < 10u) {
        return 1u; /* 10-bit ONE preamble */
    }
    uint32_t octet_idx = (pos - 10u) / 10u;
    uint32_t bit_in_frame = (pos - 10u) % 10u;
    if (bit_in_frame == 0u) {
        return 0u; /* Start bit (0) */
    }
    if (bit_in_frame == 9u) {
        return 1u; /* Stop bit (1) */
    }
    uint8_t octet = k_v8_cm_jm_octets[octet_idx];
    return (uint8_t)((octet >> (bit_in_frame - 1u)) & 1u);
}

uint32_t modem_dds_freq_to_inc(float freq_hz)
{
    if (freq_hz <= 0.0f) {
        return 0;
    }
    double ratio = (double)freq_hz * 4294967296.0 / (double)MODEM_DSP_SAMPLE_RATE;
    return (uint32_t)(ratio + 0.5);
}

static int16_t sine_lut_q15(uint32_t phase)
{
    uint32_t quadrant = (phase >> 30) & 0x03u;
    uint32_t idx_frac = (phase >> 16) & 0x3FFFu; /* 14 bits inside quadrant */
    uint32_t idx      = idx_frac >> 8;           /* 0..63 */
    uint32_t frac     = idx_frac & 0xFFu;        /* 8-bit interpolation fraction */

    if (quadrant & 1u) {
        idx  = 63u - idx;
        frac = 255u - frac;
    }

    int32_t y0 = k_quarter_sine_q15[idx];
    int32_t y1 = k_quarter_sine_q15[idx + 1u];
    int32_t val = y0 + (((y1 - y0) * (int32_t)frac) >> 8);

    return (quadrant & 2u) ? (int16_t)(-val) : (int16_t)val;
}

static int16_t cosine_lut_q15(uint32_t phase)
{
    return sine_lut_q15(phase + 0x40000000u);
}

int16_t modem_dds_step(modem_dds_t *dds)
{
    int32_t s = sine_lut_q15(dds->phase);
    dds->phase += dds->phase_inc;
    return (int16_t)((s * (int32_t)dds->gain_q15) >> 15);
}

void modem_scrambler_init(modem_scrambler_t *scr, modem_scrambler_type_t type, uint32_t seed)
{
    scr->shift_reg = (seed != 0) ? seed : 0x5A5A55AAu;
    scr->ones_run_count = 0;
    scr->type = type;
}

uint8_t modem_scrambler_next_bit(modem_scrambler_t *scr, uint8_t in_bit)
{
    uint8_t b = in_bit & 1u;
    uint8_t tap_a = 0;
    uint8_t tap_b = 0;

    switch (scr->type) {
    case SCRAMBLER_V22BIS:
        /* ITU-T V.22bis Section 3.3: G(x) = 1 + x^-14 + x^-17 with 64-consecutive-1s guard */
        tap_a = (uint8_t)((scr->shift_reg >> 13) & 1u);
        tap_b = (uint8_t)((scr->shift_reg >> 16) & 1u);
        if (scr->ones_run_count >= 64) {
            b ^= 1u;
            scr->ones_run_count = 0;
        }
        break;
    case SCRAMBLER_V32_GPC:
        /* Call mode: G(x) = 1 + x^-18 + x^-23 */
        tap_a = (uint8_t)((scr->shift_reg >> 17) & 1u);
        tap_b = (uint8_t)((scr->shift_reg >> 22) & 1u);
        break;
    case SCRAMBLER_V32_GPA:
    default:
        /* Answer mode: G(x) = 1 + x^-5 + x^-23 */
        tap_a = (uint8_t)((scr->shift_reg >> 4) & 1u);
        tap_b = (uint8_t)((scr->shift_reg >> 22) & 1u);
        break;
    }

    uint8_t out_bit = (uint8_t)((b ^ tap_a ^ tap_b) & 1u);
    scr->shift_reg = (scr->shift_reg << 1) | out_bit;
    if (out_bit == 1) {
        scr->ones_run_count++;
    } else {
        scr->ones_run_count = 0;
    }
    return out_bit;
}

static void biquad_init_pstn(modem_biquad_t *hp, modem_biquad_t *lp)
{
    /*
     * 24 kHz sample rate 2nd-Order Butterworth PSTN Line Filter:
     *   - High-Pass: fc = 300.0 Hz (-3.01 dB @ 300 Hz)
     *   - Low-Pass:  fc = 3400.0 Hz (-3.01 dB @ 3400 Hz)
     * Exact bilinear-transform coefficients scaled in Q14 (16384 = 1.0)
     */
    memset(hp, 0, sizeof(*hp));
    hp->b0 =  15499;
    hp->b1 = -30998;
    hp->b2 =  15499;
    hp->a1 = -30950;
    hp->a2 =  14662;

    memset(lp, 0, sizeof(*lp));
    lp->b0 =  1960;
    lp->b1 =  3920;
    lp->b2 =  1960;
    lp->a1 = -13308;
    lp->a2 =   4763;
}

static int16_t biquad_step(modem_biquad_t *bq, int16_t x)
{
    int64_t acc = (int64_t)bq->b0 * x
                + (int64_t)bq->b1 * bq->x1
                + (int64_t)bq->b2 * bq->x2
                - (int64_t)bq->a1 * bq->y1
                - (int64_t)bq->a2 * bq->y2
                + (int64_t)bq->err;
    int32_t y = (int32_t)(acc >> 14);
    bq->err = (int32_t)(acc - ((int64_t)y * 16384));
    if (y > 32767)  y = 32767;
    if (y < -32768) y = -32768;

    bq->x2 = bq->x1;
    bq->x1 = x;
    bq->y2 = bq->y1;
    bq->y1 = y;
    return (int16_t)y;
}

static void fsk_stream_reset(modem_fsk_stream_t *s)
{
    memset(s, 0, sizeof(*s));
    s->current_bit = 1; /* Idle mark state = binary 1 */
}

static void fsk_stream_push(modem_fsk_stream_t *s, uint8_t byte)
{
    if (s->count >= MODEM_DSP_FSK_FIFO_SIZE) {
        return;
    }
    s->fifo[s->head] = byte;
    s->head = (uint8_t)((s->head + 1u) % MODEM_DSP_FSK_FIFO_SIZE);
    s->count++;
}

static uint8_t fsk_stream_step_300baud(modem_fsk_stream_t *s)
{
    /* 24000 Hz / 300 baud = 80 samples per bit */
    if (s->sample_accum == 0) {
        if (s->bits_remaining == 0) {
            if (s->count > 0) {
                uint8_t b = s->fifo[s->tail];
                s->tail = (uint8_t)((s->tail + 1u) % MODEM_DSP_FSK_FIFO_SIZE);
                s->count--;
                /* Frame: Start bit (0), 8 data bits LSB-first, Stop bit (1) */
                s->shift_frame = (uint16_t)(((uint16_t)b << 1) | (1u << 9));
                s->bits_remaining = 10;
            } else {
                s->current_bit = 1; /* Idle Mark */
            }
        }
        if (s->bits_remaining > 0) {
            s->current_bit = (uint8_t)(s->shift_frame & 1u);
            s->shift_frame >>= 1;
            s->bits_remaining--;
        }
    }
    s->sample_accum++;
    if (s->sample_accum >= (MODEM_DSP_SAMPLE_RATE / 300)) {
        s->sample_accum = 0;
    }
    return s->current_bit;
}

void modem_dsp_init(modem_dsp_t *dsp)
{
    memset(dsp, 0, sizeof(*dsp));
    dsp->volume = 2;       /* ATL2: Medium */
    dsp->speaker_mode = 1; /* ATM1: On until carrier */
    dsp->sequence_done = true;
    biquad_init_pstn(&dsp->pstn_hp, &dsp->pstn_lp);
    modem_scrambler_init(&dsp->tx_scrambler, SCRAMBLER_V22BIS, 0x13579BDFu);
    modem_scrambler_init(&dsp->rx_scrambler, SCRAMBLER_V22BIS, 0x2468ACE1u);
    fsk_stream_reset(&dsp->fsk_tx);
    fsk_stream_reset(&dsp->fsk_rx);
}

static void dtmf_lookup_freqs(char digit, float *row_hz, float *col_hz)
{
    static const float rows[4] = { 697.0f, 770.0f, 852.0f, 941.0f };
    static const float cols[4] = { 1209.0f, 1336.0f, 1477.0f, 1633.0f };
    int r = -1, c = -1;

    switch (toupper((unsigned char)digit)) {
    case '1': r = 0; c = 0; break;
    case '2': r = 0; c = 1; break;
    case '3': r = 0; c = 2; break;
    case 'A': r = 0; c = 3; break;
    case '4': r = 1; c = 0; break;
    case '5': r = 1; c = 1; break;
    case '6': r = 1; c = 2; break;
    case 'B': r = 1; c = 3; break;
    case '7': r = 2; c = 0; break;
    case '8': r = 2; c = 1; break;
    case '9': r = 2; c = 2; break;
    case 'C': r = 2; c = 3; break;
    case '*': r = 3; c = 0; break;
    case '0': r = 3; c = 1; break;
    case '#': r = 3; c = 2; break;
    case 'D': r = 3; c = 3; break;
    default:  break;
    }

    if (r >= 0 && c >= 0) {
        *row_hz = rows[r];
        *col_hz = cols[c];
    } else {
        *row_hz = 0.0f;
        *col_hz = 0.0f;
    }
}

void modem_dsp_dial_str_to_digits(const char *dial_target, char *digits_out, size_t max_len)
{
    if (!digits_out || max_len == 0) {
        return;
    }
    size_t out_idx = 0;
    if (!dial_target) {
        digits_out[0] = '\0';
        return;
    }

    /* Map phone digits directly, and map hostname letters via ITU E.161 keypad */
    for (size_t i = 0; dial_target[i] != '\0' && out_idx + 1 < max_len; i++) {
        unsigned char ch = (unsigned char)toupper((unsigned char)dial_target[i]);
        char mapped = 0;

        if ((ch >= '0' && ch <= '9') || ch == '*' || ch == '#' || ch == ',') {
            mapped = (char)ch;
        } else if (ch >= 'A' && ch <= 'C') {
            mapped = '2';
        } else if (ch >= 'D' && ch <= 'F') {
            mapped = '3';
        } else if (ch >= 'G' && ch <= 'I') {
            mapped = '4';
        } else if (ch >= 'J' && ch <= 'L') {
            mapped = '5';
        } else if (ch >= 'M' && ch <= 'O') {
            mapped = '6';
        } else if (ch >= 'P' && ch <= 'S') {
            mapped = '7';
        } else if (ch >= 'T' && ch <= 'V') {
            mapped = '8';
        } else if (ch >= 'W' && ch <= 'Z') {
            mapped = '9';
        }

        if (mapped != 0) {
            digits_out[out_idx++] = mapped;
        }
    }

    /* Cap hostname DTMF length to 11 digits (e.g., 1-XXX-XXX-XXXX) for realistic pacing */
    if (out_idx > 11) {
        out_idx = 11;
    }
    digits_out[out_idx] = '\0';
}

static void setup_dtmf_digit(modem_dsp_t *dsp, char digit)
{
    if (digit == ',') {
        dsp->tones[0].gain_q15 = 0;
        dsp->tones[1].gain_q15 = 0;
        return;
    }
    float r_hz = 0.0f, c_hz = 0.0f;
    dtmf_lookup_freqs(digit, &r_hz, &c_hz);
    dsp->tones[0].phase_inc = modem_dds_freq_to_inc(r_hz);
    dsp->tones[0].gain_q15  = (r_hz > 0.0f) ? 11000 : 0;
    dsp->tones[1].phase_inc = modem_dds_freq_to_inc(c_hz);
    dsp->tones[1].gain_q15  = (c_hz > 0.0f) ? 13000 : 0; /* +1.5 dB high-group twist */
    dsp->active_tones = 2;
}

void modem_dsp_apply_command(modem_dsp_t *dsp, const audio_cmd_t *cmd)
{
    if (!dsp || !cmd) {
        return;
    }

    dsp->volume = cmd->volume;
    dsp->speaker_mode = cmd->speaker_mode;
    dsp->eu_profile = cmd->eu_profile;

    if (cmd->type == AUDIO_CMD_SET_VOLUME) {
        return;
    }

    dsp->active_mode = cmd->type;
    dsp->modulation = cmd->modulation;
    dsp->answer_mode = cmd->answer_mode;
    dsp->sample_cursor = 0;
    dsp->stage_idx = 0;
    dsp->stage_sample = 0;
    dsp->active_tones = 0;
    dsp->carrier_active = (cmd->type == AUDIO_CMD_CARRIER_DATA_FSK);

    switch (cmd->type) {
    case AUDIO_CMD_STOP:
        dsp->sequence_done = true;
        break;

    case AUDIO_CMD_OFF_HOOK_CLICK:
        /* 25 ms off-hook mechanical relay impulse + line settle */
        dsp->sequence_done = false;
        break;

    case AUDIO_CMD_DIAL_TONE:
        /* Continuous dial tone: 350+440 Hz (NA) or 425 Hz (EU) */
        dsp->sequence_done = true;
        if (dsp->eu_profile) {
            dsp->tones[0].phase_inc = modem_dds_freq_to_inc(425.0f);
            dsp->tones[0].gain_q15  = 12000;
            dsp->active_tones = 1;
        } else {
            dsp->tones[0].phase_inc = modem_dds_freq_to_inc(350.0f);
            dsp->tones[0].gain_q15  = 9000;
            dsp->tones[1].phase_inc = modem_dds_freq_to_inc(440.0f);
            dsp->tones[1].gain_q15  = 9000;
            dsp->active_tones = 2;
        }
        break;

    case AUDIO_CMD_DIAL_DTMF: {
        uint32_t ms = (cmd->dtmf_ms >= 40) ? cmd->dtmf_ms : 70;
        dsp->dtmf_on_samples  = (MODEM_DSP_SAMPLE_RATE * ms) / 1000;
        dsp->dtmf_off_samples = (MODEM_DSP_SAMPLE_RATE * ms) / 1000;
        memcpy(dsp->dial_digits, cmd->digits, sizeof(dsp->dial_digits) - 1);
        dsp->dial_digits[sizeof(dsp->dial_digits) - 1] = '\0';
        dsp->dial_digit_idx = 0;
        if (dsp->dial_digits[0] != '\0') {
            setup_dtmf_digit(dsp, dsp->dial_digits[0]);
            dsp->sequence_done = false;
        } else {
            dsp->sequence_done = true;
        }
        break;
    }

    case AUDIO_CMD_DIAL_PULSE:
        memcpy(dsp->dial_digits, cmd->digits, sizeof(dsp->dial_digits) - 1);
        dsp->dial_digits[sizeof(dsp->dial_digits) - 1] = '\0';
        dsp->dial_digit_idx = 0;
        if (dsp->dial_digits[0] != '\0') {
            char d = dsp->dial_digits[0];
            dsp->pulse_remaining = (d == '0') ? 10 : (uint8_t)((d >= '1' && d <= '9') ? (d - '0') : 1);
            dsp->sequence_done = false;
        } else {
            dsp->sequence_done = true;
        }
        break;

    case AUDIO_CMD_RINGBACK:
        /* 440 + 480 Hz (2s ON / 4s OFF cadence) */
        dsp->tones[0].phase_inc = modem_dds_freq_to_inc(440.0f);
        dsp->tones[0].gain_q15  = 9000;
        dsp->tones[1].phase_inc = modem_dds_freq_to_inc(480.0f);
        dsp->tones[1].gain_q15  = 9000;
        dsp->active_tones = 2;
        dsp->sequence_done = false;
        break;

    case AUDIO_CMD_BUSY:
    case AUDIO_CMD_REORDER:
        /* 480 + 620 Hz (500ms/500ms for Busy; 250ms/250ms for Reorder) */
        dsp->tones[0].phase_inc = modem_dds_freq_to_inc(480.0f);
        dsp->tones[0].gain_q15  = 10000;
        dsp->tones[1].phase_inc = modem_dds_freq_to_inc(620.0f);
        dsp->tones[1].gain_q15  = 10000;
        dsp->active_tones = 2;
        dsp->sequence_done = false;
        break;

    case AUDIO_CMD_HANDSHAKE:
        dsp->sequence_done = false;
        dsp->ansam_mod_15hz.phase = 0;
        dsp->ansam_mod_15hz.phase_inc = modem_dds_freq_to_inc(15.0f);
        dsp->ansam_mod_15hz.gain_q15 = 6553; /* 20% AM modulation depth */
        dsp->ansam_reversal_counter = 0;
        modem_scrambler_init(&dsp->tx_scrambler,
                             cmd->answer_mode ? SCRAMBLER_V32_GPA : SCRAMBLER_V32_GPC,
                             0x1F2E3D4Cu);
        modem_scrambler_init(&dsp->rx_scrambler,
                             cmd->answer_mode ? SCRAMBLER_V32_GPC : SCRAMBLER_V32_GPA,
                             0x5A6B7C8Du);
        break;

    case AUDIO_CMD_CARRIER_DATA_FSK:
        dsp->sequence_done = true;
        fsk_stream_reset(&dsp->fsk_tx);
        fsk_stream_reset(&dsp->fsk_rx);
        dsp->tx_carrier.gain_q15 = 7000;  /* Local hybrid sidetone (-6 dB) */
        dsp->rx_carrier.gain_q15 = 14000; /* Remote carrier */
        break;

    default:
        dsp->sequence_done = true;
        break;
    }
}

bool modem_dsp_is_sequence_done(const modem_dsp_t *dsp)
{
    return dsp ? dsp->sequence_done : true;
}

void modem_dsp_push_fsk_tx_byte(modem_dsp_t *dsp, uint8_t byte)
{
    if (dsp) {
        fsk_stream_push(&dsp->fsk_tx, byte);
    }
}

void modem_dsp_push_fsk_rx_byte(modem_dsp_t *dsp, uint8_t byte)
{
    if (dsp) {
        fsk_stream_push(&dsp->fsk_rx, byte);
    }
}

/* Synthesize 2100 Hz ANSam (with 450ms 180-deg phase reversals and optional 15 Hz AM) */
static int16_t synth_ansam_sample(modem_dsp_t *dsp, bool with_15hz_am)
{
    if (dsp->stage_sample == 0) {
        dsp->tones[0].phase_inc = modem_dds_freq_to_inc(2100.0f);
        dsp->tones[0].gain_q15 = 16000;
        dsp->ansam_reversal_counter = 0;
    }

    /* 450 ms = 10800 samples at 24 kHz */
    dsp->ansam_reversal_counter++;
    if (dsp->ansam_reversal_counter >= (MODEM_DSP_SAMPLE_RATE * 450 / 1000)) {
        dsp->ansam_reversal_counter = 0;
        dsp->tones[0].phase += 0x80000000u; /* Instant 180-degree phase reversal */
    }

    int32_t sample = modem_dds_step(&dsp->tones[0]);
    if (with_15hz_am) {
        int32_t am = modem_dds_step(&dsp->ansam_mod_15hz); /* +/- 6553 */
        sample = (sample * (32767 + am)) >> 15;
    }
    return (int16_t)sample;
}

/* Synthesize passband DPSK / QAM symbol stream clocked by ITU-T LFSR Scrambler */
static int16_t synth_scrambled_qam(modem_dsp_t *dsp,
                                   float carrier_hz,
                                   uint32_t baud_rate,
                                   bool qam16_mode,
                                   bool s1_unscrambled_0011,
                                   bool reset_carrier,
                                   int16_t gain_q15)
{
    if (reset_carrier) {
        dsp->tx_carrier.phase = 0;
        dsp->tx_carrier.phase_inc = modem_dds_freq_to_inc(carrier_hz);
        dsp->symbol_rate = baud_rate;
        /* Pre-load symbol_accum so symbol 0 triggers on sample 0 with exact 40-sample period */
        dsp->symbol_accum = MODEM_DSP_SAMPLE_RATE - baud_rate;
        dsp->carrier_phase_idx = 0;
        dsp->sym_i = 6000;
        dsp->sym_q = 6000;
        dsp->filt_i = 0;
        dsp->filt_q = 0;
    }

    dsp->symbol_accum += dsp->symbol_rate;
    if (dsp->symbol_accum >= MODEM_DSP_SAMPLE_RATE) {
        dsp->symbol_accum -= MODEM_DSP_SAMPLE_RATE;
        uint8_t q_dibit;
        uint8_t sub_idx = 0x01u; /* 1200 bps 4-DPSK outer constellation point */

        if (s1_unscrambled_0011) {
            /* ITU-T V.22bis S1: unscrambled alternating dibit 00 and 11 at 600 baud */
            uint32_t sym_num = dsp->stage_sample / (MODEM_DSP_SAMPLE_RATE / baud_rate);
            q_dibit = (sym_num & 1u) ? 3u : 0u;
        } else {
            /* First dibit selects differential quadrant rotation per ITU-T V.22bis Table 1 */
            uint8_t b0 = modem_scrambler_next_bit(&dsp->tx_scrambler, 1);
            uint8_t b1 = modem_scrambler_next_bit(&dsp->tx_scrambler, 1);
            q_dibit = (uint8_t)((b0 << 1) | b1);
            if (qam16_mode) {
                uint8_t b2 = modem_scrambler_next_bit(&dsp->tx_scrambler, 1);
                uint8_t b3 = modem_scrambler_next_bit(&dsp->tx_scrambler, 1);
                sub_idx = (uint8_t)((b2 << 1) | b3);
            }
        }
        dsp->carrier_phase_idx = (uint8_t)((dsp->carrier_phase_idx + k_v22bis_phase_steps[q_dibit]) & 3u);
        uint8_t pt = (uint8_t)((dsp->carrier_phase_idx << 2) | sub_idx);
        dsp->sym_i = k_v22bis_constellation_i[pt];
        dsp->sym_q = k_v22bis_constellation_q[pt];
    }

    /* Baseband pulse-shaping filter (tau = 8 samples @ 24 kHz -> ~300 Hz Nyquist roll-off) */
    dsp->filt_i += (int16_t)((dsp->sym_i - dsp->filt_i) >> 3);
    dsp->filt_q += (int16_t)((dsp->sym_q - dsp->filt_q) >> 3);

    int32_t cos_c = cosine_lut_q15(dsp->tx_carrier.phase);
    int32_t sin_c = sine_lut_q15(dsp->tx_carrier.phase);
    dsp->tx_carrier.phase += dsp->tx_carrier.phase_inc;

    int32_t passband = ((int32_t)dsp->filt_i * cos_c - (int32_t)dsp->filt_q * sin_c) >> 15;
    return (int16_t)((passband * gain_q15) >> 15);
}

/* Synthesize one sample of the selected ITU-T / Bell Handshake State Machine */
static int16_t render_handshake_sample(modem_dsp_t *dsp)
{
    const uint32_t sr = MODEM_DSP_SAMPLE_RATE;
    int32_t out = 0;

    switch (dsp->modulation) {
    case MODEM_MOD_BELL103:
        /*
         * Bell 103 (300 bps FSK):
         * Stage 0 (0.6s): Answer sends 2225 Hz Mark tone
         * Stage 1 (0.7s): Full-duplex FSK handshake (Orig 1270 Hz + Ans 2225 Hz with FSK training)
         */
        if (dsp->stage_idx == 0) {
            if (dsp->stage_sample == 0) {
                dsp->tones[0].phase_inc = modem_dds_freq_to_inc(2225.0f);
                dsp->tones[0].gain_q15  = 15000;
            }
            out = modem_dds_step(&dsp->tones[0]);
            if (dsp->stage_sample >= (sr * 600 / 1000)) {
                dsp->stage_idx = 1;
                dsp->stage_sample = 0;
                return (int16_t)out;
            }
        } else {
            if (dsp->stage_sample == 0) {
                dsp->tones[0].phase_inc = modem_dds_freq_to_inc(2225.0f);
                dsp->tones[0].gain_q15  = 12000;
                dsp->tones[1].phase_inc = modem_dds_freq_to_inc(1270.0f);
                dsp->tones[1].gain_q15  = 8000;
            }
            out = (int32_t)modem_dds_step(&dsp->tones[0]) + modem_dds_step(&dsp->tones[1]);
            if (dsp->stage_sample >= (sr * 700 / 1000)) {
                dsp->sequence_done = true;
            }
        }
        break;

    case MODEM_MOD_V21:
        /*
         * ITU-T V.21 (300 bps FSK):
         * Stage 0 (1.0s): 2100 Hz CED answer tone
         * Stage 1 (75ms): Silence
         * Stage 2 (0.7s): 300-baud FSK warble (Ch2 1650/1850 Hz + Ch1 980/1180 Hz)
         */
        if (dsp->stage_idx == 0) {
            if (dsp->stage_sample == 0) {
                dsp->tones[0].phase_inc = modem_dds_freq_to_inc(2100.0f);
                dsp->tones[0].gain_q15  = 15000;
            }
            out = modem_dds_step(&dsp->tones[0]);
            if (dsp->stage_sample >= sr) {
                dsp->stage_idx = 1;
                dsp->stage_sample = 0;
                return (int16_t)out;
            }
        } else if (dsp->stage_idx == 1) {
            out = 0;
            if (dsp->stage_sample >= (sr * 75 / 1000)) {
                dsp->stage_idx = 2;
                dsp->stage_sample = 0;
                return 0;
            }
        } else {
            if ((dsp->stage_sample % (sr / 300)) == 0) {
                uint8_t b_ans  = modem_scrambler_next_bit(&dsp->rx_scrambler, 1);
                uint8_t b_orig = modem_scrambler_next_bit(&dsp->tx_scrambler, 1);
                dsp->tones[0].phase_inc = modem_dds_freq_to_inc(b_ans ? 1650.0f : 1850.0f);
                dsp->tones[0].gain_q15  = 11000;
                dsp->tones[1].phase_inc = modem_dds_freq_to_inc(b_orig ? 980.0f : 1180.0f);
                dsp->tones[1].gain_q15  = 7000;
            }
            out = (int32_t)modem_dds_step(&dsp->tones[0]) + modem_dds_step(&dsp->tones[1]);
            if (dsp->stage_sample >= (sr * 700 / 1000)) {
                dsp->sequence_done = true;
            }
        }
        break;

    case MODEM_MOD_BELL212A:
    case MODEM_MOD_V22:
    case MODEM_MOD_V22BIS: {
        /*
         * ITU-T V.22bis / Bell 212A (1200 / 2400 bps):
         * Stage 0 (1.0s): Answer tone (2100 Hz for V.22bis, 2225 Hz for Bell 212A)
         * Stage 1 (75ms): Silence
         * Stage 2 (100ms = 60 symbols): S1 unscrambled alternating dibit 00/11 at 600 baud
         * Stage 3 (416.7ms = 250 symbols): Scrambled (1 + x^-14 + x^-17) binary 1s at 1200 bps (4-DPSK)
         * Stage 4 (500ms = 300 symbols): Scrambled binary 1s at 2400 bps (16-QAM) or 1200 bps (4-DPSK)
         */
        float v22_carrier_hz = dsp->answer_mode ? 2400.0f : 1200.0f;
        if (dsp->stage_idx == 0) {
            if (dsp->stage_sample == 0) {
                float ans_hz = (dsp->modulation == MODEM_MOD_BELL212A) ? 2225.0f : 2100.0f;
                dsp->tones[0].phase_inc = modem_dds_freq_to_inc(ans_hz);
                dsp->tones[0].gain_q15  = 15000;
            }
            out = modem_dds_step(&dsp->tones[0]);
            if (dsp->stage_sample >= sr) {
                dsp->stage_idx = 1;
                dsp->stage_sample = 0;
                return (int16_t)out;
            }
        } else if (dsp->stage_idx == 1) {
            out = 0;
            if (dsp->stage_sample >= (sr * 75 / 1000)) {
                dsp->stage_idx = 2;
                dsp->stage_sample = 0;
                modem_scrambler_init(&dsp->tx_scrambler, SCRAMBLER_V22BIS, 0x13579BDFu);
                return 0;
            }
        } else if (dsp->stage_idx == 2) {
            /* S1: 78 symbols (130 ms = 3120 samples) of unscrambled alternating dibit 00 and 11 */
            out = synth_scrambled_qam(dsp, v22_carrier_hz, 600, false, true,
                                      (dsp->stage_sample == 0), 15000);
            if (dsp->stage_sample + 1 >= (sr * 130 / 1000)) {
                dsp->stage_idx = 3;
                dsp->stage_sample = 0;
                return (int16_t)out;
            }
        } else if (dsp->stage_idx == 3) {
            /* 270 symbols (450 ms = 10800 samples) of scrambled binary 1s at 1200 bps (phase-continuous from S1) */
            out = synth_scrambled_qam(dsp, v22_carrier_hz, 600, false, false, false, 15000);
            if (dsp->stage_sample + 1 >= (sr * 450 / 1000)) {
                dsp->stage_idx = 4;
                dsp->stage_sample = 0;
                return (int16_t)out;
            }
        } else {
            /* 300 symbols (500 ms = 12000 samples) of scrambled binary 1s at 2400 bps (16-QAM) or 1200 bps */
            bool is_qam16 = (dsp->modulation == MODEM_MOD_V22BIS);
            out = synth_scrambled_qam(dsp, v22_carrier_hz, 600, is_qam16, false, false, 15000);
            if (dsp->stage_sample + 1 >= (sr * 500 / 1000)) {
                dsp->sequence_done = true;
            }
        }
        break;
    }

    case MODEM_MOD_V32_4800:
    case MODEM_MOD_V32_9600:
    case MODEM_MOD_V32BIS_14400:
        /*
         * ITU-T V.32 / V.32bis (4800 - 14400 bps):
         * Stage 0 (1.45s): 2100 Hz ANS_PR with three 450 ms phase reversals (450, 900, 1350 ms per G.165/V.25)
         * Stage 1 (0.7s): Alternating 600 Hz (Tone A) & 3000 Hz (Tone B) AA/BB echo training ("bong-bong")
         * Stage 2 (1.1s): 2400-baud scrambled Trellis QAM TRN & Rate R1/R2/R3/E on 1800 Hz carrier
         */
        if (dsp->stage_idx == 0) {
            out = synth_ansam_sample(dsp, false);
            if (dsp->stage_sample >= (sr * 1450 / 1000)) {
                dsp->stage_idx = 1;
                dsp->stage_sample = 0;
                return (int16_t)out;
            }
        } else if (dsp->stage_idx == 1) {
            if (dsp->stage_sample == 0) {
                dsp->tones[0].phase_inc = modem_dds_freq_to_inc(600.0f);
                dsp->tones[0].gain_q15  = 11000;
                dsp->tones[1].phase_inc = modem_dds_freq_to_inc(3000.0f);
                dsp->tones[1].gain_q15  = 11000;
                dsp->tones[2].phase_inc = modem_dds_freq_to_inc(1800.0f);
                dsp->tones[2].gain_q15  = 7000;
            }
            /* Toggle AA / BB phase states every 110 ms for echo canceller delay measurement */
            if ((dsp->stage_sample % (sr * 110 / 1000)) == 0) {
                dsp->tones[0].phase += 0x80000000u;
                dsp->tones[1].phase += 0x80000000u;
            }
            out = (int32_t)modem_dds_step(&dsp->tones[0])
                + (int32_t)modem_dds_step(&dsp->tones[1])
                + (int32_t)modem_dds_step(&dsp->tones[2]);
            if (dsp->stage_sample >= (sr * 700 / 1000)) {
                dsp->stage_idx = 2;
                dsp->stage_sample = 0;
                return (int16_t)out;
            }
        } else {
            out = synth_scrambled_qam(dsp, 1800.0f, 2400, true, false,
                                      (dsp->stage_sample == 0), 16000);
            if (dsp->stage_sample >= (sr * 1100 / 1000)) {
                dsp->sequence_done = true;
            }
        }
        break;

    case MODEM_MOD_AUTO_V90:
    case MODEM_MOD_V34_28800:
    case MODEM_MOD_V34_33600:
    case MODEM_MOD_V90_56000:
    default:
        /*
         * ITU-T V.34 / V.90 4-Phase Handshake:
         * Stage 0 (0.9s): V.8 ANSam (2100 Hz + 15 Hz AM + 450 ms reversals) overlaid with
         *                 V.8 CI/CM (980/1180 Hz) & JM (1650/1850 Hz) 300-bps FSK warble
         * Stage 1 (0.55s): Phase 2 INFO0 DPSK + Tone A (2400 Hz) / Tone B (1200 Hz) phase flips ("bong-bong")
         * Stage 2 (0.55s): Phase 2 L1/L2 21-tone Line Probing Comb (150 Hz..3750 Hz @ 150 Hz spacing)
         * Stage 3 (1.1s): Phase 3 & 4 Equalizer Training (S, PP, TRN, MP) at 3200 baud on 1920 Hz carrier
         */
        /*
         * ITU-T V.34 / V.90 4-Phase Handshake:
         * Stage 0 (2.1s): V.8 Phase 1:
         *   - 0..1450 ms: 2100 Hz ANSam (20% 15 Hz AM + three 450 ms phase reversals at 450, 900, 1350 ms)
         *   - 1450..2100 ms: V.8 CM (V.21 Ch1 980/1180 Hz) & JM (V.21 Ch2 1650/1850 Hz) 300-bps FSK frames
         * Stage 1 (0.55s): Phase 2 INFO0 DPSK + Tone A (2400 Hz) / Tone B (1200 Hz) phase flips ("bong-bong")
         * Stage 2 (0.55s): Phase 2 L1/L2 21-tone Line Probing Comb (150 Hz..3750 Hz @ 150 Hz spacing)
         * Stage 3 (1.1s): Phase 3 & 4 Equalizer Training (S, PP, TRN, MP) at 3200 baud on 1920 Hz carrier
         */
        if (dsp->stage_idx == 0) {
            uint32_t v8_fsk_start = (sr * 1450) / 1000;
            if (dsp->stage_sample < v8_fsk_start) {
                out = synth_ansam_sample(dsp, true);
            } else {
                uint32_t fsk_sample = dsp->stage_sample - v8_fsk_start;
                if ((fsk_sample % (sr / 300)) == 0) {
                    uint32_t bit_idx = fsk_sample / (sr / 300);
                    uint8_t cm_bit = v8_get_cm_jm_bit(bit_idx);
                    uint8_t jm_bit = v8_get_cm_jm_bit(bit_idx);
                    /* ITU-T V.21 Table 1: Bit 1 (Mark) = 980/1650 Hz, Bit 0 (Space) = 1180/1850 Hz */
                    dsp->tones[1].phase_inc = modem_dds_freq_to_inc(cm_bit ? 980.0f : 1180.0f);
                    dsp->tones[1].gain_q15  = 11000;
                    dsp->tones[2].phase_inc = modem_dds_freq_to_inc(jm_bit ? 1650.0f : 1850.0f);
                    dsp->tones[2].gain_q15  = 11000;
                }
                out = (int32_t)modem_dds_step(&dsp->tones[1]) + modem_dds_step(&dsp->tones[2]);
            }
            if (dsp->stage_sample >= (sr * 2100 / 1000)) {
                dsp->stage_idx = 1;
                dsp->stage_sample = 0;
                return (int16_t)out;
            }
        } else if (dsp->stage_idx == 1) {
            if (dsp->stage_sample == 0) {
                dsp->tones[0].phase_inc = modem_dds_freq_to_inc(2400.0f); /* Tone A */
                dsp->tones[0].gain_q15  = 11000;
                dsp->tones[1].phase_inc = modem_dds_freq_to_inc(1200.0f); /* Tone B */
                dsp->tones[1].gain_q15  = 11000;
            }
            /* Phase transitions on Tone A and Tone B every 90 ms */
            if ((dsp->stage_sample % (sr * 90 / 1000)) == 0) {
                dsp->tones[0].phase += 0x80000000u;
                dsp->tones[1].phase += 0x80000000u;
            }
            out = (int32_t)modem_dds_step(&dsp->tones[0]) + modem_dds_step(&dsp->tones[1]);
            if (dsp->stage_sample >= (sr * 550 / 1000)) {
                dsp->stage_idx = 2;
                dsp->stage_sample = 0;
                return (int16_t)out;
            }
        } else if (dsp->stage_idx == 2) {
            /* 21-tone V.34 Line Probing Comb (L1 at -6 dB for 250ms, L2 at -16 dB for 300ms) */
            if (dsp->stage_sample == 0) {
                for (int i = 0; i < 21; i++) {
                    /* Apply Schroeder quadratic phase offset so 21 tones don't crest simultaneously */
                    dsp->tones[i].phase = (uint32_t)(i * i * 0x0A3D70A3u);
                    dsp->tones[i].phase_inc = modem_dds_freq_to_inc((float)k_v34_comb_freqs_hz[i]);
                    dsp->tones[i].gain_q15 = 1650;
                }
            } else if (dsp->stage_sample == (sr * 250 / 1000)) {
                /* L2: drop probing level by 10 dB */
                for (int i = 0; i < 21; i++) {
                    dsp->tones[i].gain_q15 = 600;
                }
            }
            int32_t comb_sum = 0;
            for (int i = 0; i < 21; i++) {
                comb_sum += modem_dds_step(&dsp->tones[i]);
            }
            out = comb_sum;
            if (dsp->stage_sample >= (sr * 550 / 1000)) {
                dsp->stage_idx = 3;
                dsp->stage_sample = 0;
                return (int16_t)out;
            }
        } else {
            /* Phase 3 & 4 high-rate equalizer training (3200 baud QAM on 1920 Hz carrier) */
            out = synth_scrambled_qam(dsp, 1920.0f, 3200, true, false,
                                      (dsp->stage_sample == 0), 16500);
            if (dsp->stage_sample >= (sr * 1100 / 1000)) {
                dsp->sequence_done = true;
            }
        }
        break;
    }

    dsp->stage_sample++;
    if (out > 32767)  out = 32767;
    if (out < -32768) out = -32768;
    return (int16_t)out;
}

static int16_t apply_speaker_policy(const modem_dsp_t *dsp, int16_t sample)
{
    /*
     * Hayes ATM Speaker Modes:
     *   M0: Speaker always OFF
     *   M1: Speaker ON during dialing & training, OFF once carrier is up
     *   M2: Speaker always ON
     *   M3: Speaker OFF during dialing, ON during training, OFF once carrier is up
     */
    if (dsp->speaker_mode == 0) {
        return 0;
    }
    if ((dsp->speaker_mode == 1 || dsp->speaker_mode == 3) && dsp->carrier_active) {
        return 0;
    }
    if (dsp->speaker_mode == 3 &&
        (dsp->active_mode == AUDIO_CMD_DIAL_TONE ||
         dsp->active_mode == AUDIO_CMD_DIAL_DTMF ||
         dsp->active_mode == AUDIO_CMD_DIAL_PULSE)) {
        return 0;
    }

    /* Hayes ATL0..ATL3 Volume Attenuation */
    static const int16_t k_vol_scale_q15[4] = {
        4096,   /* ATL0: Very Low (-18 dB) */
        10240,  /* ATL1: Low      (-10 dB) */
        20480,  /* ATL2: Medium   ( -4 dB) */
        32767   /* ATL3: High     (  0 dB) */
    };
    uint8_t vol_idx = (dsp->volume <= 3) ? dsp->volume : 2;
    return (int16_t)(((int32_t)sample * k_vol_scale_q15[vol_idx]) >> 15);
}

void modem_dsp_render(modem_dsp_t *dsp, int16_t *pcm_out, size_t num_samples)
{
    if (!dsp || !pcm_out) {
        return;
    }

    const uint32_t sr = MODEM_DSP_SAMPLE_RATE;

    for (size_t i = 0; i < num_samples; i++) {
        int32_t raw = 0;

        switch (dsp->active_mode) {
        case AUDIO_CMD_STOP:
            raw = 0;
            break;

        case AUDIO_CMD_OFF_HOOK_CLICK:
            /* 4 ms damped mechanical relay transient followed by subtle line settle */
            if (dsp->sample_cursor < (sr * 4 / 1000)) {
                raw = (dsp->sample_cursor & 4u) ? 18000 : -14000;
                raw = (raw * (int32_t)(100 - dsp->sample_cursor)) / 100;
            } else if (dsp->sample_cursor >= (sr * 25 / 1000)) {
                dsp->sequence_done = true;
            }
            break;

        case AUDIO_CMD_DIAL_TONE:
            for (uint8_t t = 0; t < dsp->active_tones; t++) {
                raw += modem_dds_step(&dsp->tones[t]);
            }
            break;

        case AUDIO_CMD_DIAL_DTMF:
            if (!dsp->sequence_done) {
                char cur = dsp->dial_digits[dsp->dial_digit_idx];
                uint32_t total_win = (cur == ',')
                    ? (sr * 2) /* 2-second comma pause */
                    : (dsp->dtmf_on_samples + dsp->dtmf_off_samples);

                if (cur != ',' && dsp->stage_sample < dsp->dtmf_on_samples) {
                    raw = (int32_t)modem_dds_step(&dsp->tones[0]) + modem_dds_step(&dsp->tones[1]);
                }

                dsp->stage_sample++;
                if (dsp->stage_sample >= total_win) {
                    dsp->stage_sample = 0;
                    dsp->dial_digit_idx++;
                    char next_ch = dsp->dial_digits[dsp->dial_digit_idx];
                    if (next_ch == '\0') {
                        dsp->sequence_done = true;
                        dsp->active_mode = AUDIO_CMD_STOP;
                    } else {
                        setup_dtmf_digit(dsp, next_ch);
                    }
                }
            }
            break;

        case AUDIO_CMD_DIAL_PULSE:
            /* 10 pulses per second (60 ms break / 40 ms make) + 500 ms inter-digit pause */
            if (!dsp->sequence_done) {
                uint32_t pulse_period = sr / 10; /* 2400 samples (100 ms) */
                if (dsp->pulse_remaining > 0) {
                    /* Relay click transient at break (0 ms) and make (60 ms) */
                    uint32_t make_offset = (pulse_period * 60) / 100;
                    if (dsp->stage_sample < 48 ||
                        (dsp->stage_sample >= make_offset && dsp->stage_sample < make_offset + 48)) {
                        raw = (dsp->stage_sample & 2u) ? 16000 : -16000;
                    }
                    dsp->stage_sample++;
                    if (dsp->stage_sample >= pulse_period) {
                        dsp->stage_sample = 0;
                        dsp->pulse_remaining--;
                    }
                } else {
                    /* 400 ms inter-digit pause */
                    dsp->stage_sample++;
                    if (dsp->stage_sample >= (sr * 400 / 1000)) {
                        dsp->stage_sample = 0;
                        dsp->dial_digit_idx++;
                        char next_ch = dsp->dial_digits[dsp->dial_digit_idx];
                        if (next_ch == '\0') {
                            dsp->sequence_done = true;
                            dsp->active_mode = AUDIO_CMD_STOP;
                        } else {
                            dsp->pulse_remaining = (next_ch == '0') ? 10 :
                                (uint8_t)((next_ch >= '1' && next_ch <= '9') ? (next_ch - '0') : 1);
                        }
                    }
                }
            }
            break;

        case AUDIO_CMD_RINGBACK: {
            /* 1.2s ON / 1.8s OFF cadence (1 complete ringback cycle before handshake) */
            uint32_t on_len = (sr * 1200) / 1000;
            uint32_t total_len = (sr * 2200) / 1000;
            if (dsp->sample_cursor < on_len) {
                raw = (int32_t)modem_dds_step(&dsp->tones[0]) + modem_dds_step(&dsp->tones[1]);
            }
            if (dsp->sample_cursor >= total_len) {
                dsp->sequence_done = true;
            }
            break;
        }

        case AUDIO_CMD_BUSY:
        case AUDIO_CMD_REORDER: {
            uint32_t half_cycle = (dsp->active_mode == AUDIO_CMD_REORDER) ? (sr / 4) : (sr / 2);
            if (((dsp->sample_cursor / half_cycle) & 1u) == 0) {
                raw = (int32_t)modem_dds_step(&dsp->tones[0]) + modem_dds_step(&dsp->tones[1]);
            }
            if (dsp->sample_cursor >= (sr * 3)) {
                dsp->sequence_done = true;
                dsp->active_mode = AUDIO_CMD_STOP;
            }
            break;
        }

        case AUDIO_CMD_HANDSHAKE:
            if (!dsp->sequence_done) {
                raw = render_handshake_sample(dsp);
            }
            break;

        case AUDIO_CMD_CARRIER_DATA_FSK: {
            /* Live 300-baud full-duplex FSK modulation of real serial/TCP bytes */
            uint8_t tx_bit = fsk_stream_step_300baud(&dsp->fsk_tx);
            uint8_t rx_bit = fsk_stream_step_300baud(&dsp->fsk_rx);

            float tx_hz, rx_hz;
            if (dsp->modulation == MODEM_MOD_V21) {
                tx_hz = tx_bit ? 980.0f  : 1180.0f;
                rx_hz = rx_bit ? 1650.0f : 1850.0f;
            } else {
                /* Bell 103: Originate 1270(M)/1070(S) Hz, Answer 2225(M)/2025(S) Hz */
                tx_hz = tx_bit ? 1270.0f : 1070.0f;
                rx_hz = rx_bit ? 2225.0f : 2025.0f;
            }
            dsp->tx_carrier.phase_inc = modem_dds_freq_to_inc(tx_hz);
            dsp->rx_carrier.phase_inc = modem_dds_freq_to_inc(rx_hz);
            raw = (int32_t)modem_dds_step(&dsp->tx_carrier) + modem_dds_step(&dsp->rx_carrier);
            break;
        }

        default:
            raw = 0;
            break;
        }

        dsp->sample_cursor++;
        if (raw > 32767)  raw = 32767;
        if (raw < -32768) raw = -32768;

        /* Pass through 300-3400 Hz PSTN Bandpass Filter */
        int16_t filtered = biquad_step(&dsp->pstn_hp, (int16_t)raw);
        filtered = biquad_step(&dsp->pstn_lp, filtered);

        pcm_out[i] = apply_speaker_policy(dsp, filtered);
    }
}
