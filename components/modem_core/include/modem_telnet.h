#ifndef MODEM_TELNET_H
#define MODEM_TELNET_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* RFC 854 Telnet Protocol Constants */
#define TELNET_IAC      255
#define TELNET_DONT     254
#define TELNET_DO       253
#define TELNET_WONT     252
#define TELNET_WILL     251
#define TELNET_SB       250
#define TELNET_GA       249
#define TELNET_NOP      241
#define TELNET_SE       240

/* RFC 856 / 857 / 858 / 1091 Telnet Options */
#define TELOPT_BINARY   0
#define TELOPT_ECHO     1
#define TELOPT_SGA      3
#define TELOPT_TTYPE    24
#define TELOPT_NAWS     31

typedef enum {
    TELNET_RX_DATA = 0,
    TELNET_RX_IAC,
    TELNET_RX_WILL,
    TELNET_RX_WONT,
    TELNET_RX_DO,
    TELNET_RX_DONT,
    TELNET_RX_SB,
    TELNET_RX_SB_DATA,
    TELNET_RX_SB_IAC
} modem_telnet_rx_state_t;

typedef struct {
    bool                    enabled;        /* true = RFC 854 Telnet mode, false = Raw TCP */
    modem_telnet_rx_state_t rx_state;
    uint8_t                 sb_option;
    uint8_t                 sb_buf[16];
    uint8_t                 sb_len;
    bool                    binary_tx;
    bool                    binary_rx;
} modem_telnet_t;

void modem_telnet_init(modem_telnet_t *tn, bool enabled);

/*
 * Process bytes received from the remote network socket (`net_in`, `net_len`):
 * - Unescapes `0xFF 0xFF` into a single literal `0xFF` for the serial host (critical for ZMODEM).
 * - Filters out Telnet IAC commands and writes automatic negotiation replies into `net_reply_out`.
 */
void modem_telnet_process_net_rx(modem_telnet_t *tn,
                                 const uint8_t *net_in,
                                 size_t net_len,
                                 uint8_t *serial_out,
                                 size_t serial_max,
                                 size_t *serial_len,
                                 uint8_t *net_reply_out,
                                 size_t net_reply_max,
                                 size_t *net_reply_len);

/*
 * Format bytes received from the local serial host (`serial_in`, `serial_len`) for transmission
 * over the network socket:
 * - In Telnet mode, doubles every literal `0xFF` -> `0xFF 0xFF`.
 * - In Raw TCP mode, copies bytes unmodified.
 * Note: `net_out` should have capacity >= `2 * serial_len`.
 */
size_t modem_telnet_format_serial_tx(const modem_telnet_t *tn,
                                     const uint8_t *serial_in,
                                     size_t serial_len,
                                     uint8_t *net_out,
                                     size_t net_max);

#ifdef __cplusplus
}
#endif

#endif /* MODEM_TELNET_H */
