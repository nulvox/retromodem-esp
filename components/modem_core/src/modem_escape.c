#include "modem_escape.h"

static uint64_t guard_time_us(uint8_t s12_guard_20ms)
{
    /* S12 is in 1/50th second (20 ms = 20,000 us) units */
    return (uint64_t)s12_guard_20ms * 20000ULL;
}

void modem_escape_init(modem_escape_t *esc, uint64_t now_us)
{
    if (!esc) {
        return;
    }
    esc->state = ESCAPE_STATE_WAIT_PRE_GUARD;
    esc->plus_count = 0;
    esc->last_byte_time_us = now_us;
}

size_t modem_escape_feed_byte(modem_escape_t *esc,
                              uint8_t byte,
                              uint64_t now_us,
                              uint8_t s2_escape_char,
                              uint8_t s12_guard_20ms,
                              uint8_t forward_out[4])
{
    if (!esc || !forward_out) {
        return 0;
    }

    /* S2 > 127 disables the escape sequence per Hayes specification */
    if (s2_escape_char > 127) {
        esc->last_byte_time_us = now_us;
        forward_out[0] = byte;
        return 1;
    }

    uint64_t guard_us = guard_time_us(s12_guard_20ms);
    uint64_t elapsed_us = (now_us >= esc->last_byte_time_us)
                        ? (now_us - esc->last_byte_time_us)
                        : 0;

    /* Promote WAIT_PRE_GUARD -> ARMED if sufficient silence elapsed before this byte */
    if (esc->state == ESCAPE_STATE_WAIT_PRE_GUARD && elapsed_us >= guard_us) {
        esc->state = ESCAPE_STATE_ARMED;
    }

    switch (esc->state) {
    case ESCAPE_STATE_WAIT_PRE_GUARD:
        esc->last_byte_time_us = now_us;
        forward_out[0] = byte;
        return 1;

    case ESCAPE_STATE_ARMED:
        esc->last_byte_time_us = now_us;
        if (byte == s2_escape_char) {
            esc->state = ESCAPE_STATE_COUNTING;
            esc->plus_count = 1;
            return 0; /* Withhold 1st '+' */
        }
        esc->state = ESCAPE_STATE_WAIT_PRE_GUARD;
        forward_out[0] = byte;
        return 1;

    case ESCAPE_STATE_COUNTING:
        /* Inter-character gap must be strictly less than guard_us (when guard_us > 0) */
        if (byte == s2_escape_char && (guard_us == 0 || elapsed_us < guard_us)) {
            esc->last_byte_time_us = now_us;
            esc->plus_count++;
            if (esc->plus_count == 3) {
                esc->state = ESCAPE_STATE_POST_GUARD;
            }
            return 0; /* Withhold 2nd/3rd '+' */
        } else {
            /* Aborted: flush withheld '+' characters and handle the new byte */
            size_t out_len = 0;
            for (uint8_t i = 0; i < esc->plus_count; i++) {
                forward_out[out_len++] = s2_escape_char;
            }
            esc->plus_count = 0;
            esc->last_byte_time_us = now_us;

            /* If this new byte arrived after >= guard_us silence and is '+', it starts a new sequence! */
            if (guard_us > 0 && elapsed_us >= guard_us && byte == s2_escape_char) {
                esc->state = ESCAPE_STATE_COUNTING;
                esc->plus_count = 1;
                return out_len;
            }

            esc->state = ESCAPE_STATE_WAIT_PRE_GUARD;
            forward_out[out_len++] = byte;
            return out_len;
        }

    case ESCAPE_STATE_POST_GUARD:
    default: {
        /* Any byte arriving before post-guard expires cancels the escape! */
        size_t out_len = 0;
        for (uint8_t i = 0; i < esc->plus_count; i++) {
            forward_out[out_len++] = s2_escape_char;
        }
        forward_out[out_len++] = byte;
        esc->plus_count = 0;
        esc->state = ESCAPE_STATE_WAIT_PRE_GUARD;
        esc->last_byte_time_us = now_us;
        return out_len;
    }
    }
}

bool modem_escape_check_timer(modem_escape_t *esc,
                              uint64_t now_us,
                              uint8_t s2_escape_char,
                              uint8_t s12_guard_20ms,
                              uint8_t flush_out[3],
                              size_t *flush_len)
{
    if (flush_len) {
        *flush_len = 0;
    }
    if (!esc || s2_escape_char > 127) {
        return false;
    }

    uint64_t guard_us = guard_time_us(s12_guard_20ms);
    uint64_t elapsed_us = (now_us >= esc->last_byte_time_us)
                        ? (now_us - esc->last_byte_time_us)
                        : 0;

    if (esc->state == ESCAPE_STATE_WAIT_PRE_GUARD && elapsed_us >= guard_us) {
        esc->state = ESCAPE_STATE_ARMED;
        return false;
    }

    if (esc->state == ESCAPE_STATE_COUNTING && guard_us > 0 && elapsed_us >= guard_us) {
        /* Timed out after 1 or 2 '+' characters: flush them to the remote host */
        if (flush_out && flush_len) {
            for (uint8_t i = 0; i < esc->plus_count; i++) {
                flush_out[i] = s2_escape_char;
            }
            *flush_len = esc->plus_count;
        }
        esc->plus_count = 0;
        esc->state = ESCAPE_STATE_ARMED; /* Silence of >= guard_us has now elapsed */
        return false;
    }

    if (esc->state == ESCAPE_STATE_POST_GUARD && elapsed_us >= guard_us) {
        /* Complete +++ escape sequence with pre- and post-guard silence verified! */
        esc->plus_count = 0;
        esc->state = ESCAPE_STATE_WAIT_PRE_GUARD;
        esc->last_byte_time_us = now_us;
        return true;
    }

    return false;
}
