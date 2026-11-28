#ifndef MODEM_PACER_H
#define MODEM_PACER_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Sub-Millisecond Token-Bucket DCE Baud Rate Pacer
 *
 * Accrues bit tokens at the negotiated DCE carrier line rate (e.g., 300, 1200,
 * 2400, 9600, 14400, 28800, 33600, 56000 bps). Each byte transferred over the
 * 8N1 serial link consumes 10 bit tokens (1 start + 8 data + 1 stop bit).
 *
 * By reading from the TCP socket only up to `modem_pacer_available_bytes()`,
 * TCP window backpressure naturally throttles the remote BBS without buffering
 * stale kilobytes in RAM.
 */
typedef struct {
    uint32_t    dce_bps;
    uint64_t    last_update_us;
    uint64_t    bit_tokens_fp;      /* Fixed-point: bit_tokens * 1,000,000 */
    uint64_t    max_burst_fp;
} modem_pacer_t;

void   modem_pacer_init(modem_pacer_t *pacer, uint32_t dce_bps, uint64_t now_us);
void   modem_pacer_set_rate(modem_pacer_t *pacer, uint32_t dce_bps, uint64_t now_us);
size_t modem_pacer_available_bytes(modem_pacer_t *pacer, uint64_t now_us);
void   modem_pacer_consume_bytes(modem_pacer_t *pacer, size_t num_bytes);

#ifdef __cplusplus
}
#endif

#endif /* MODEM_PACER_H */
