#include "modem_telnet.h"
#include <string.h>

void modem_telnet_init(modem_telnet_t *tn, bool enabled)
{
    if (!tn) {
        return;
    }
    memset(tn, 0, sizeof(*tn));
    tn->enabled = enabled;
    tn->rx_state = TELNET_RX_DATA;
}

static void emit_reply3(uint8_t *buf, size_t max_len, size_t *cur_len,
                        uint8_t cmd, uint8_t opt)
{
    if (!buf || !cur_len || (*cur_len + 3 > max_len)) {
        return;
    }
    buf[(*cur_len)++] = TELNET_IAC;
    buf[(*cur_len)++] = cmd;
    buf[(*cur_len)++] = opt;
}

static void handle_subnegotiation(modem_telnet_t *tn,
                                  uint8_t *reply_buf,
                                  size_t reply_max,
                                  size_t *reply_len)
{
    /* RFC 1091 Terminal-Type Subnegotiation: IAC SB TTYPE SEND (1) IAC SE */
    if (tn->sb_option == TELOPT_TTYPE && tn->sb_len >= 1 && tn->sb_buf[0] == 1) {
        static const uint8_t ttype_ansi[] = {
            TELNET_IAC, TELNET_SB, TELOPT_TTYPE, 0, 'A', 'N', 'S', 'I', TELNET_IAC, TELNET_SE
        };
        if (reply_buf && reply_len && (*reply_len + sizeof(ttype_ansi) <= reply_max)) {
            memcpy(&reply_buf[*reply_len], ttype_ansi, sizeof(ttype_ansi));
            *reply_len += sizeof(ttype_ansi);
        }
    }
}

void modem_telnet_process_net_rx(modem_telnet_t *tn,
                                 const uint8_t *net_in,
                                 size_t net_len,
                                 uint8_t *serial_out,
                                 size_t serial_max,
                                 size_t *serial_len,
                                 uint8_t *net_reply_out,
                                 size_t net_reply_max,
                                 size_t *net_reply_len)
{
    if (serial_len)    *serial_len = 0;
    if (net_reply_len) *net_reply_len = 0;
    if (!tn || !net_in || !serial_out || !serial_len) {
        return;
    }

    /* Raw TCP passthrough mode */
    if (!tn->enabled) {
        size_t copy_len = (net_len <= serial_max) ? net_len : serial_max;
        memcpy(serial_out, net_in, copy_len);
        *serial_len = copy_len;
        return;
    }

    for (size_t i = 0; i < net_len; i++) {
        uint8_t b = net_in[i];

        switch (tn->rx_state) {
        case TELNET_RX_DATA:
            if (b == TELNET_IAC) {
                tn->rx_state = TELNET_RX_IAC;
            } else if (*serial_len < serial_max) {
                serial_out[(*serial_len)++] = b;
            }
            break;

        case TELNET_RX_IAC:
            switch (b) {
            case TELNET_IAC:
                /* Escaped 0xFF 0xFF -> single literal 0xFF data byte */
                if (*serial_len < serial_max) {
                    serial_out[(*serial_len)++] = 0xFF;
                }
                tn->rx_state = TELNET_RX_DATA;
                break;
            case TELNET_WILL:
                tn->rx_state = TELNET_RX_WILL;
                break;
            case TELNET_WONT:
                tn->rx_state = TELNET_RX_WONT;
                break;
            case TELNET_DO:
                tn->rx_state = TELNET_RX_DO;
                break;
            case TELNET_DONT:
                tn->rx_state = TELNET_RX_DONT;
                break;
            case TELNET_SB:
                tn->rx_state = TELNET_RX_SB;
                break;
            default:
                /* NOP, GA, etc.: ignore and return to DATA */
                tn->rx_state = TELNET_RX_DATA;
                break;
            }
            break;

        case TELNET_RX_WILL:
            if (b == TELOPT_BINARY || b == TELOPT_SGA || b == TELOPT_ECHO) {
                if (b == TELOPT_BINARY) {
                    tn->binary_rx = true;
                }
                emit_reply3(net_reply_out, net_reply_max, net_reply_len, TELNET_DO, b);
            } else {
                emit_reply3(net_reply_out, net_reply_max, net_reply_len, TELNET_DONT, b);
            }
            tn->rx_state = TELNET_RX_DATA;
            break;

        case TELNET_RX_WONT:
            if (b == TELOPT_BINARY) {
                tn->binary_rx = false;
            }
            emit_reply3(net_reply_out, net_reply_max, net_reply_len, TELNET_DONT, b);
            tn->rx_state = TELNET_RX_DATA;
            break;

        case TELNET_RX_DO:
            if (b == TELOPT_BINARY || b == TELOPT_SGA || b == TELOPT_TTYPE) {
                if (b == TELOPT_BINARY) {
                    tn->binary_tx = true;
                }
                emit_reply3(net_reply_out, net_reply_max, net_reply_len, TELNET_WILL, b);
            } else if (b == TELOPT_NAWS) {
                /* Report standard 80x24 ANSI terminal window size */
                emit_reply3(net_reply_out, net_reply_max, net_reply_len, TELNET_WILL, TELOPT_NAWS);
                static const uint8_t naws_80x24[] = {
                    TELNET_IAC, TELNET_SB, TELOPT_NAWS, 0, 80, 0, 24, TELNET_IAC, TELNET_SE
                };
                if (net_reply_out && net_reply_len &&
                    (*net_reply_len + sizeof(naws_80x24) <= net_reply_max)) {
                    memcpy(&net_reply_out[*net_reply_len], naws_80x24, sizeof(naws_80x24));
                    *net_reply_len += sizeof(naws_80x24);
                }
            } else {
                emit_reply3(net_reply_out, net_reply_max, net_reply_len, TELNET_WONT, b);
            }
            tn->rx_state = TELNET_RX_DATA;
            break;

        case TELNET_RX_DONT:
            if (b == TELOPT_BINARY) {
                tn->binary_tx = false;
            }
            emit_reply3(net_reply_out, net_reply_max, net_reply_len, TELNET_WONT, b);
            tn->rx_state = TELNET_RX_DATA;
            break;

        case TELNET_RX_SB:
            tn->sb_option = b;
            tn->sb_len = 0;
            tn->rx_state = TELNET_RX_SB_DATA;
            break;

        case TELNET_RX_SB_DATA:
            if (b == TELNET_IAC) {
                tn->rx_state = TELNET_RX_SB_IAC;
            } else if (tn->sb_len < sizeof(tn->sb_buf)) {
                tn->sb_buf[tn->sb_len++] = b;
            }
            break;

        case TELNET_RX_SB_IAC:
            if (b == TELNET_SE) {
                handle_subnegotiation(tn, net_reply_out, net_reply_max, net_reply_len);
                tn->rx_state = TELNET_RX_DATA;
            } else if (b == TELNET_IAC) {
                if (tn->sb_len < sizeof(tn->sb_buf)) {
                    tn->sb_buf[tn->sb_len++] = 0xFF;
                }
                tn->rx_state = TELNET_RX_SB_DATA;
            } else {
                tn->rx_state = TELNET_RX_DATA;
            }
            break;
        }
    }
}

size_t modem_telnet_format_serial_tx(const modem_telnet_t *tn,
                                     const uint8_t *serial_in,
                                     size_t serial_len,
                                     uint8_t *net_out,
                                     size_t net_max)
{
    if (!tn || !serial_in || !net_out) {
        return 0;
    }

    if (!tn->enabled) {
        size_t copy_len = (serial_len <= net_max) ? serial_len : net_max;
        memcpy(net_out, serial_in, copy_len);
        return copy_len;
    }

    size_t out_idx = 0;
    for (size_t i = 0; i < serial_len; i++) {
        uint8_t b = serial_in[i];
        if (b == TELNET_IAC) {
            if (out_idx + 2 > net_max) {
                break;
            }
            net_out[out_idx++] = TELNET_IAC;
            net_out[out_idx++] = TELNET_IAC;
        } else {
            if (out_idx + 1 > net_max) {
                break;
            }
            net_out[out_idx++] = b;
        }
    }
    return out_idx;
}
