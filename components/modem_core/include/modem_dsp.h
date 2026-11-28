#ifndef MODEM_DSP_H
#define MODEM_DSP_H

#include "modem_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MODEM_DSP_SAMPLE_RATE       24000
#define MODEM_DSP_MAX_TONES         24
#define MODEM_DSP_FSK_FIFO_SIZE     64

/* ITU-T Self-Synchronizing Polynomial Scrambler */
typedef enum {
    SCRAMBLER_V22BIS = 0,          /* 1 + x^-14 + x^-17 (with 64-consecutive-1s guard per V.22bis 3.3) */
    SCRAMBLER_V32_GPC,             /* 1 + x^-18 + x^-23 (Call mode) */
    SCRAMBLER_V32_GPA              /* 1 + x^-5  + x^-23 (Answer mode) */
} modem_scrambler_type_t;

typedef struct {
    uint32_t                shift_reg;
    uint8_t                 ones_run_count;
    modem_scrambler_type_t  type;
} modem_scrambler_t;

/* Phase-Continuous 32-bit Direct Digital Synthesis (DDS) Oscillator */
typedef struct {
    uint32_t    phase;
    uint32_t    phase_inc;
    int16_t     gain_q15;          /* 0..32767 linear amplitude */
} modem_dds_t;

/* 2nd-Order IIR Biquad Filter (Direct Form I in Q14 fixed-point with 1st-order error feedback) */
typedef struct {
    int32_t b0, b1, b2;
    int32_t a1, a2;
    int32_t x1, x2;
    int32_t y1, y2;
    int32_t err;
} modem_biquad_t;

/* Live 300-baud FSK Byte Serializer (1 start + 8 data + 1 stop bit) */
typedef struct {
    uint8_t     fifo[MODEM_DSP_FSK_FIFO_SIZE];
    uint8_t     head;
    uint8_t     tail;
    uint8_t     count;
    uint16_t    shift_frame;
    uint8_t     bits_remaining;
    uint32_t    sample_accum;
    uint8_t     current_bit;
} modem_fsk_stream_t;

/* Complete DSP Synthesizer Context (Runs exclusively on Core 1) */
typedef struct {
    audio_cmd_type_t    active_mode;
    modem_modulation_t  modulation;
    bool                answer_mode;
    bool                eu_profile;
    uint8_t             volume;         /* ATL0..3 */
    uint8_t             speaker_mode;   /* ATM0..3 */
    bool                carrier_active;

    uint32_t            sample_cursor;  /* Samples elapsed in current state */
    uint32_t            stage_idx;      /* Current handshake or sequence step */
    uint32_t            stage_sample;   /* Samples elapsed in current stage */
    bool                sequence_done;  /* Set true when finite command finishes */

    /* Dialing sequencer state */
    char                dial_digits[32];
    uint8_t             dial_digit_idx;
    uint8_t             pulse_remaining;
    uint32_t            dtmf_on_samples;
    uint32_t            dtmf_off_samples;

    /* DDS Oscillator Bank (supports up to 21 simultaneous V.34 probing tones) */
    modem_dds_t         tones[MODEM_DSP_MAX_TONES];
    uint8_t             active_tones;

    /* Carrier & Symbol Modulator State */
    modem_dds_t         tx_carrier;
    modem_dds_t         rx_carrier;
    modem_scrambler_t   tx_scrambler;
    modem_scrambler_t   rx_scrambler;
    uint32_t            symbol_accum;
    uint32_t            symbol_rate;
    int16_t             sym_i, sym_q;
    int16_t             prev_i, prev_q;
    int16_t             filt_i, filt_q;
    uint8_t             carrier_phase_idx;

    /* ANSam (2100 Hz with 450ms phase reversals + 15 Hz AM) */
    modem_dds_t         ansam_mod_15hz;
    uint32_t            ansam_reversal_counter;

    /* Live 300-baud FSK streams for ATM2 live acoustic data */
    modem_fsk_stream_t  fsk_tx;
    modem_fsk_stream_t  fsk_rx;

    /* PSTN 300-3400 Hz Line Filter */
    modem_biquad_t      pstn_hp;
    modem_biquad_t      pstn_lp;
} modem_dsp_t;

void modem_dsp_init(modem_dsp_t *dsp);
void modem_dsp_apply_command(modem_dsp_t *dsp, const audio_cmd_t *cmd);
bool modem_dsp_is_sequence_done(const modem_dsp_t *dsp);

/* Generate `num_samples` of 16-bit mono 24 kHz PCM audio */
void modem_dsp_render(modem_dsp_t *dsp, int16_t *pcm_out, size_t num_samples);

/* Feed live TX/RX data bytes for 300-baud FSK modulation when ATM2 is active */
void modem_dsp_push_fsk_tx_byte(modem_dsp_t *dsp, uint8_t byte);
void modem_dsp_push_fsk_rx_byte(modem_dsp_t *dsp, uint8_t byte);

/* Deterministic conversion of a dial target (phone number or hostname:port) into dialable digits */
void modem_dsp_dial_str_to_digits(const char *dial_target, char *digits_out, size_t max_len);

/* Low-level building blocks exposed for unit testing */
uint32_t modem_dds_freq_to_inc(float freq_hz);
int16_t  modem_dds_step(modem_dds_t *dds);
void     modem_scrambler_init(modem_scrambler_t *scr, modem_scrambler_type_t type, uint32_t seed);
uint8_t  modem_scrambler_next_bit(modem_scrambler_t *scr, uint8_t in_bit);

#ifdef __cplusplus
}
#endif

#endif /* MODEM_DSP_H */
