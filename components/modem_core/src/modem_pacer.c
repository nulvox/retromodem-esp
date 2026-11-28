#include "modem_pacer.h"

#define PACER_FP_SCALE          1000000ULL
#define PACER_BITS_PER_BYTE     10ULL

static void compute_max_burst(modem_pacer_t *pacer)
{
    /*
     * Allow a small natural burst window (~25 ms worth of bits, minimum 1 byte = 10 bits)
     * so 1 kHz RTOS task wakes never starve high baud rates while keeping 300 baud smooth
     * (at 300 bps, 25 ms = 7.5 bits -> capped to 10 bits = 1 byte at a time!).
     */
    uint64_t burst_bits = ((uint64_t)pacer->dce_bps * 25ULL) / 1000ULL;
    if (burst_bits < PACER_BITS_PER_BYTE) {
        burst_bits = PACER_BITS_PER_BYTE;
    }
    pacer->max_burst_fp = burst_bits * PACER_FP_SCALE;
}

void modem_pacer_init(modem_pacer_t *pacer, uint32_t dce_bps, uint64_t now_us)
{
    if (!pacer) {
        return;
    }
    pacer->dce_bps = dce_bps;
    pacer->last_update_us = now_us;
    pacer->bit_tokens_fp = 0;
    compute_max_burst(pacer);
}

void modem_pacer_set_rate(modem_pacer_t *pacer, uint32_t dce_bps, uint64_t now_us)
{
    if (!pacer) {
        return;
    }
    pacer->dce_bps = dce_bps;
    pacer->last_update_us = now_us;
    pacer->bit_tokens_fp = 0;
    compute_max_burst(pacer);
}

size_t modem_pacer_available_bytes(modem_pacer_t *pacer, uint64_t now_us)
{
    if (!pacer) {
        return 0;
    }
    if (pacer->dce_bps == 0) {
        return 1024; /* Unthrottled if set to 0 */
    }

    if (now_us > pacer->last_update_us) {
        uint64_t delta_us = now_us - pacer->last_update_us;
        pacer->last_update_us = now_us;
        pacer->bit_tokens_fp += (uint64_t)pacer->dce_bps * delta_us;
        if (pacer->bit_tokens_fp > pacer->max_burst_fp) {
            pacer->bit_tokens_fp = pacer->max_burst_fp;
        }
    }

    return (size_t)(pacer->bit_tokens_fp / (PACER_BITS_PER_BYTE * PACER_FP_SCALE));
}

void modem_pacer_consume_bytes(modem_pacer_t *pacer, size_t num_bytes)
{
    if (!pacer || pacer->dce_bps == 0) {
        return;
    }
    uint64_t cost_fp = (uint64_t)num_bytes * PACER_BITS_PER_BYTE * PACER_FP_SCALE;
    if (pacer->bit_tokens_fp >= cost_fp) {
        pacer->bit_tokens_fp -= cost_fp;
    } else {
        pacer->bit_tokens_fp = 0;
    }
}
