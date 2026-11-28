#ifndef MODEM_ESCAPE_H
#define MODEM_ESCAPE_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Hayes Patented Time-Independent Escape Sequence (TIES / Guard-Time +++ Detector)
 *
 * State Machine:
 *   1. WAIT_PRE_GUARD: Wait for >= T_guard (S12 * 20 ms) of complete DTE TX silence.
 *   2. ARMED:          Pre-guard silence satisfied. First `S2` ('+') moves to COUNTING(1).
 *                      Any other byte resets to WAIT_PRE_GUARD.
 *   3. COUNTING:       Accepts 2nd and 3rd `S2` characters provided inter-character delta
 *                      is < T_guard. Any non-S2 byte or slow arrival flushes withheld '+'
 *                      bytes and resets to WAIT_PRE_GUARD.
 *   4. POST_GUARD:     All 3 `S2` characters received. Wait for >= T_guard of trailing
 *                      DTE TX silence. If any byte arrives before T_guard expires, flush
 *                      all 3 withheld '+' bytes + the new byte and reset to WAIT_PRE_GUARD.
 *                      If T_guard expires with zero bytes, trigger escape to ONLINE_COMMAND!
 */

typedef enum {
    ESCAPE_STATE_WAIT_PRE_GUARD = 0,
    ESCAPE_STATE_ARMED,
    ESCAPE_STATE_COUNTING,
    ESCAPE_STATE_POST_GUARD
} modem_escape_state_t;

typedef struct {
    modem_escape_state_t    state;
    uint8_t                 plus_count;
    uint64_t                last_byte_time_us;
} modem_escape_t;

/* Initialize or reset escape detector when entering ONLINE state (now_us = current time) */
void modem_escape_init(modem_escape_t *esc, uint64_t now_us);

/*
 * Feed one DTE TX byte into the escape detector.
 *
 * Returns the number of bytes (0..4) written into `forward_out` that should be
 * transmitted to the remote network socket immediately.
 * While counting '+' characters after a valid pre-guard, those '+' characters are
 * withheld in case the sequence completes into an escape. If the sequence is aborted,
 * all withheld '+' characters plus the aborting byte are returned in `forward_out`.
 */
size_t modem_escape_feed_byte(modem_escape_t *esc,
                              uint8_t byte,
                              uint64_t now_us,
                              uint8_t s2_escape_char,
                              uint8_t s12_guard_20ms,
                              uint8_t forward_out[4]);

/*
 * Periodic timer check while in ONLINE mode.
 *
 * - Returns true if the POST_GUARD silence timer expired cleanly (modem should
 *   transition to ONLINE_COMMAND and emit "OK").
 * - If the user paused too long after only 1 or 2 '+' characters in COUNTING state,
 *   flushes those withheld '+' bytes into `flush_out` (*flush_len = 1..2) and returns false.
 */
bool modem_escape_check_timer(modem_escape_t *esc,
                              uint64_t now_us,
                              uint8_t s2_escape_char,
                              uint8_t s12_guard_20ms,
                              uint8_t flush_out[3],
                              size_t *flush_len);

#ifdef __cplusplus
}
#endif

#endif /* MODEM_ESCAPE_H */
