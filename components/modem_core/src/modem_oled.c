#include "modem_oled.h"
#include <string.h>
#include <stdio.h>

/*
 * Classic 5x7 ASCII Bitmap Font (0x20..0x7E, rendered in 6x8 character cells)
 * Each glyph has 5 vertical column bytes; bit 0 is top row (dy=0), bit 6 is bottom row (dy=6).
 */
static const uint8_t g_font_5x7[95][5] = {
    { 0x00, 0x00, 0x00, 0x00, 0x00 }, /* 0x20 ' ' */
    { 0x00, 0x00, 0x5F, 0x00, 0x00 }, /* 0x21 '!' */
    { 0x00, 0x07, 0x00, 0x07, 0x00 }, /* 0x22 '"' */
    { 0x14, 0x7F, 0x14, 0x7F, 0x14 }, /* 0x23 '#' */
    { 0x24, 0x2A, 0x7F, 0x2A, 0x12 }, /* 0x24 '$' */
    { 0x23, 0x13, 0x08, 0x64, 0x62 }, /* 0x25 '%' */
    { 0x36, 0x49, 0x55, 0x22, 0x50 }, /* 0x26 '&' */
    { 0x00, 0x05, 0x03, 0x00, 0x00 }, /* 0x27 '\'' */
    { 0x00, 0x1C, 0x22, 0x41, 0x00 }, /* 0x28 '(' */
    { 0x00, 0x41, 0x22, 0x1C, 0x00 }, /* 0x29 ')' */
    { 0x14, 0x08, 0x3E, 0x08, 0x14 }, /* 0x2A '*' */
    { 0x08, 0x08, 0x3E, 0x08, 0x08 }, /* 0x2B '+' */
    { 0x00, 0x50, 0x30, 0x00, 0x00 }, /* 0x2C ',' */
    { 0x08, 0x08, 0x08, 0x08, 0x08 }, /* 0x2D '-' */
    { 0x00, 0x60, 0x60, 0x00, 0x00 }, /* 0x2E '.' */
    { 0x20, 0x10, 0x08, 0x04, 0x02 }, /* 0x2F '/' */
    { 0x3E, 0x51, 0x49, 0x45, 0x3E }, /* 0x30 '0' */
    { 0x00, 0x42, 0x7F, 0x40, 0x00 }, /* 0x31 '1' */
    { 0x42, 0x61, 0x51, 0x49, 0x46 }, /* 0x32 '2' */
    { 0x21, 0x41, 0x45, 0x4B, 0x31 }, /* 0x33 '3' */
    { 0x18, 0x14, 0x12, 0x7F, 0x10 }, /* 0x34 '4' */
    { 0x27, 0x45, 0x45, 0x45, 0x39 }, /* 0x35 '5' */
    { 0x3C, 0x4A, 0x49, 0x49, 0x30 }, /* 0x36 '6' */
    { 0x01, 0x71, 0x09, 0x05, 0x03 }, /* 0x37 '7' */
    { 0x36, 0x49, 0x49, 0x49, 0x36 }, /* 0x38 '8' */
    { 0x06, 0x49, 0x49, 0x29, 0x1E }, /* 0x39 '9' */
    { 0x00, 0x36, 0x36, 0x00, 0x00 }, /* 0x3A ':' */
    { 0x00, 0x56, 0x36, 0x00, 0x00 }, /* 0x3B ';' */
    { 0x08, 0x14, 0x22, 0x41, 0x00 }, /* 0x3C '<' */
    { 0x14, 0x14, 0x14, 0x14, 0x14 }, /* 0x3D '=' */
    { 0x00, 0x41, 0x22, 0x14, 0x08 }, /* 0x3E '>' */
    { 0x02, 0x01, 0x51, 0x09, 0x06 }, /* 0x3F '?' */
    { 0x32, 0x49, 0x79, 0x41, 0x3E }, /* 0x40 '@' */
    { 0x7E, 0x11, 0x11, 0x11, 0x7E }, /* 0x41 'A' */
    { 0x7F, 0x49, 0x49, 0x49, 0x36 }, /* 0x42 'B' */
    { 0x3E, 0x41, 0x41, 0x41, 0x22 }, /* 0x43 'C' */
    { 0x7F, 0x41, 0x41, 0x22, 0x1C }, /* 0x44 'D' */
    { 0x7F, 0x49, 0x49, 0x49, 0x41 }, /* 0x45 'E' */
    { 0x7F, 0x09, 0x09, 0x09, 0x01 }, /* 0x46 'F' */
    { 0x3E, 0x41, 0x49, 0x49, 0x7A }, /* 0x47 'G' */
    { 0x7F, 0x08, 0x08, 0x08, 0x7F }, /* 0x48 'H' */
    { 0x00, 0x41, 0x7F, 0x41, 0x00 }, /* 0x49 'I' */
    { 0x20, 0x40, 0x41, 0x3F, 0x01 }, /* 0x4A 'J' */
    { 0x7F, 0x08, 0x14, 0x22, 0x41 }, /* 0x4B 'K' */
    { 0x7F, 0x40, 0x40, 0x40, 0x40 }, /* 0x4C 'L' */
    { 0x7F, 0x02, 0x0C, 0x02, 0x7F }, /* 0x4D 'M' */
    { 0x7F, 0x04, 0x08, 0x10, 0x7F }, /* 0x4E 'N' */
    { 0x3E, 0x41, 0x41, 0x41, 0x3E }, /* 0x4F 'O' */
    { 0x7F, 0x09, 0x09, 0x09, 0x06 }, /* 0x50 'P' */
    { 0x3E, 0x41, 0x51, 0x21, 0x5E }, /* 0x51 'Q' */
    { 0x7F, 0x09, 0x19, 0x29, 0x46 }, /* 0x52 'R' */
    { 0x46, 0x49, 0x49, 0x49, 0x31 }, /* 0x53 'S' */
    { 0x01, 0x01, 0x7F, 0x01, 0x01 }, /* 0x54 'T' */
    { 0x3F, 0x40, 0x40, 0x40, 0x3F }, /* 0x55 'U' */
    { 0x1F, 0x20, 0x40, 0x20, 0x1F }, /* 0x56 'V' */
    { 0x3F, 0x40, 0x38, 0x40, 0x3F }, /* 0x57 'W' */
    { 0x63, 0x14, 0x08, 0x14, 0x63 }, /* 0x58 'X' */
    { 0x07, 0x08, 0x70, 0x08, 0x07 }, /* 0x59 'Y' */
    { 0x61, 0x51, 0x49, 0x45, 0x43 }, /* 0x5A 'Z' */
    { 0x00, 0x7F, 0x41, 0x41, 0x00 }, /* 0x5B '[' */
    { 0x02, 0x04, 0x08, 0x10, 0x20 }, /* 0x5C '\\' */
    { 0x00, 0x41, 0x41, 0x7F, 0x00 }, /* 0x5D ']' */
    { 0x04, 0x02, 0x01, 0x02, 0x04 }, /* 0x5E '^' */
    { 0x40, 0x40, 0x40, 0x40, 0x40 }, /* 0x5F '_' */
    { 0x00, 0x01, 0x02, 0x04, 0x00 }, /* 0x60 '`' */
    { 0x20, 0x54, 0x54, 0x54, 0x78 }, /* 0x61 'a' */
    { 0x7F, 0x48, 0x44, 0x44, 0x38 }, /* 0x62 'b' */
    { 0x38, 0x44, 0x44, 0x44, 0x20 }, /* 0x63 'c' */
    { 0x38, 0x44, 0x44, 0x48, 0x7F }, /* 0x64 'd' */
    { 0x38, 0x54, 0x54, 0x54, 0x18 }, /* 0x65 'e' */
    { 0x08, 0x7E, 0x09, 0x01, 0x02 }, /* 0x66 'f' */
    { 0x0C, 0x52, 0x52, 0x52, 0x3E }, /* 0x67 'g' */
    { 0x7F, 0x08, 0x04, 0x04, 0x78 }, /* 0x68 'h' */
    { 0x00, 0x44, 0x7D, 0x40, 0x00 }, /* 0x69 'i' */
    { 0x20, 0x40, 0x44, 0x3D, 0x00 }, /* 0x6A 'j' */
    { 0x7F, 0x10, 0x28, 0x44, 0x00 }, /* 0x6B 'k' */
    { 0x00, 0x41, 0x7F, 0x40, 0x00 }, /* 0x6C 'l' */
    { 0x7C, 0x04, 0x18, 0x04, 0x78 }, /* 0x6D 'm' */
    { 0x7C, 0x08, 0x04, 0x04, 0x78 }, /* 0x6E 'n' */
    { 0x38, 0x44, 0x44, 0x44, 0x38 }, /* 0x6F 'o' */
    { 0x7C, 0x14, 0x14, 0x14, 0x08 }, /* 0x70 'p' */
    { 0x08, 0x14, 0x14, 0x18, 0x7C }, /* 0x71 'q' */
    { 0x7C, 0x08, 0x04, 0x04, 0x08 }, /* 0x72 'r' */
    { 0x48, 0x54, 0x54, 0x54, 0x20 }, /* 0x73 's' */
    { 0x04, 0x3F, 0x44, 0x40, 0x20 }, /* 0x74 't' */
    { 0x3C, 0x40, 0x40, 0x20, 0x7C }, /* 0x75 'u' */
    { 0x1C, 0x20, 0x40, 0x20, 0x1C }, /* 0x76 'v' */
    { 0x3C, 0x40, 0x30, 0x40, 0x3C }, /* 0x77 'w' */
    { 0x44, 0x28, 0x10, 0x28, 0x44 }, /* 0x78 'x' */
    { 0x0C, 0x50, 0x50, 0x50, 0x3C }, /* 0x79 'y' */
    { 0x44, 0x64, 0x54, 0x4C, 0x44 }, /* 0x7A 'z' */
    { 0x00, 0x08, 0x36, 0x41, 0x00 }, /* 0x7B '{' */
    { 0x00, 0x00, 0x7F, 0x00, 0x00 }, /* 0x7C '|' */
    { 0x00, 0x41, 0x36, 0x08, 0x00 }, /* 0x7D '}' */
    { 0x10, 0x08, 0x08, 0x10, 0x08 }  /* 0x7E '~' */
};

void modem_oled_clear(modem_oled_fb_t *fb)
{
    if (!fb) {
        return;
    }
    memset(fb->pixels, 0, sizeof(fb->pixels));
}

void modem_oled_set_pixel(modem_oled_fb_t *fb, int x, int y, bool on)
{
    if (!fb || x < 0 || x >= MODEM_OLED_WIDTH || y < 0 || y >= MODEM_OLED_HEIGHT) {
        return;
    }
    size_t idx = ((size_t)(y >> 3) * MODEM_OLED_WIDTH) + (size_t)x;
    uint8_t mask = (uint8_t)(1u << (y & 7));
    if (on) {
        fb->pixels[idx] |= mask;
    } else {
        fb->pixels[idx] &= (uint8_t)(~mask);
    }
}

bool modem_oled_get_pixel(const modem_oled_fb_t *fb, int x, int y)
{
    if (!fb || x < 0 || x >= MODEM_OLED_WIDTH || y < 0 || y >= MODEM_OLED_HEIGHT) {
        return false;
    }
    size_t idx = ((size_t)(y >> 3) * MODEM_OLED_WIDTH) + (size_t)x;
    uint8_t mask = (uint8_t)(1u << (y & 7));
    return (fb->pixels[idx] & mask) != 0;
}

void modem_oled_draw_hline(modem_oled_fb_t *fb, int x, int y, int w, bool on)
{
    if (!fb || w <= 0) {
        return;
    }
    for (int i = 0; i < w; i++) {
        modem_oled_set_pixel(fb, x + i, y, on);
    }
}

void modem_oled_fill_rect(modem_oled_fb_t *fb, int x, int y, int w, int h, bool on)
{
    if (!fb || w <= 0 || h <= 0) {
        return;
    }
    for (int dy = 0; dy < h; dy++) {
        for (int dx = 0; dx < w; dx++) {
            modem_oled_set_pixel(fb, x + dx, y + dy, on);
        }
    }
}

const uint8_t *modem_oled_glyph_5x7(char c)
{
    unsigned char uc = (unsigned char)c;
    if (uc < 0x20 || uc > 0x7E) {
        uc = '?';
    }
    return g_font_5x7[uc - 0x20];
}

void modem_oled_draw_char(modem_oled_fb_t *fb, int x, int y, char c, uint8_t scale, bool invert)
{
    if (!fb) {
        return;
    }
    if (scale == 0) {
        scale = 1;
    }
    const uint8_t *glyph = modem_oled_glyph_5x7(c);
    for (int col = 0; col < 6; col++) {
        uint8_t col_bits = (col < 5) ? glyph[col] : 0x00;
        for (int row = 0; row < 8; row++) {
            bool lit = (row < 7) ? (((col_bits >> row) & 1u) != 0) : false;
            if (invert) {
                lit = !lit;
            }
            for (uint8_t sy = 0; sy < scale; sy++) {
                for (uint8_t sx = 0; sx < scale; sx++) {
                    modem_oled_set_pixel(fb,
                                         x + col * (int)scale + (int)sx,
                                         y + row * (int)scale + (int)sy,
                                         lit);
                }
            }
        }
    }
}

int modem_oled_draw_str(modem_oled_fb_t *fb, int x, int y, const char *str, uint8_t scale, bool invert)
{
    if (!fb || !str) {
        return x;
    }
    if (scale == 0) {
        scale = 1;
    }
    int cur_x = x;
    int step = 6 * (int)scale;
    while (*str && cur_x < MODEM_OLED_WIDTH) {
        modem_oled_draw_char(fb, cur_x, y, *str++, scale, invert);
        cur_x += step;
    }
    return cur_x;
}

void modem_oled_draw_signal_bars(modem_oled_fb_t *fb, int x, int y, int8_t rssi_dbm, bool connected)
{
    if (!fb) {
        return;
    }
    int active_bars = 0;
    if (connected) {
        if (rssi_dbm >= -55) {
            active_bars = 4;
        } else if (rssi_dbm >= -67) {
            active_bars = 3;
        } else if (rssi_dbm >= -78) {
            active_bars = 2;
        } else {
            active_bars = 1;
        }
    }

    /* 4 ascending 1px vertical bars at dx = 0, 2, 4, 6 inside a 7x8 box */
    for (int b = 0; b < 4; b++) {
        int bar_h = (b + 1) * 2;
        int bx = x + (b * 2);
        int by = y + (8 - bar_h);
        if (b < active_bars) {
            modem_oled_fill_rect(fb, bx, by, 1, bar_h, true);
        } else {
            /* Baseline 1px tick when bar is inactive */
            modem_oled_set_pixel(fb, bx, y + 7, true);
        }
    }
}

static const char *short_mod_tag(modem_modulation_t mod)
{
    switch (mod) {
    case MODEM_MOD_BELL103:      return "B103";
    case MODEM_MOD_V21:          return "V.21";
    case MODEM_MOD_BELL212A:     return "B212";
    case MODEM_MOD_V22:          return "V.22";
    case MODEM_MOD_V22BIS:       return "V.22B";
    case MODEM_MOD_V32_4800:
    case MODEM_MOD_V32_9600:     return "V.32";
    case MODEM_MOD_V32BIS_14400: return "V.32B";
    case MODEM_MOD_V34_28800:
    case MODEM_MOD_V34_33600:    return "V.34";
    case MODEM_MOD_AUTO_V90:
    case MODEM_MOD_V90_56000:
    default:                     return "V.90";
    }
}

static const char *short_speed_tag(uint32_t bps)
{
    switch (bps) {
    case 300:   return "300";
    case 1200:  return "1.2k";
    case 2400:  return "2.4k";
    case 4800:  return "4.8k";
    case 9600:  return "9.6k";
    case 14400: return "14.4k";
    case 28800: return "28.8k";
    case 33600: return "33.6k";
    default:    return "56.0k";
    }
}

void modem_oled_from_session(const modem_session_t *sess,
                             uint64_t now_us,
                             modem_oled_status_t *out_status)
{
    if (!sess || !out_status) {
        return;
    }
    memset(out_status, 0, sizeof(*out_status));

    out_status->wifi_connected = sess->wifi_connected;
    out_status->wifi_rssi_dbm  = sess->wifi_rssi_dbm;
    memcpy(out_status->wifi_ssid, sess->at.wifi_ssid, sizeof(out_status->wifi_ssid));
    memcpy(out_status->wifi_ip, sess->wifi_ip_str, sizeof(out_status->wifi_ip));
    out_status->active_port = (sess->at.locked_port != MODEM_PORT_AUTO)
                            ? sess->at.locked_port
                            : sess->at.active.port_mode;
    out_status->dte_baud    = sess->at.active.dte_baud;

    out_status->state       = sess->at.state;
    out_status->off_hook    = sess->off_hook;
    out_status->tls_active  = sess->tls.active || sess->dial_tls;
    out_status->modulation  = modem_at_get_modulation(&sess->at);
    out_status->dce_bps     = modem_at_get_target_bps(&sess->at);
    memcpy(out_status->remote_host, sess->dial_host, sizeof(out_status->remote_host));
    out_status->remote_port = sess->dial_port;
    out_status->listen_port = sess->bound_listen_port
                            ? sess->bound_listen_port
                            : sess->at.active.listen_port;

    if ((sess->at.state == MODEM_STATE_ONLINE || sess->at.state == MODEM_STATE_ONLINE_COMMAND) &&
        sess->call_connected_us > 0 && now_us >= sess->call_connected_us) {
        out_status->call_duration_sec = (uint32_t)((now_us - sess->call_connected_us) / 1000000ULL);
    } else {
        out_status->call_duration_sec = 0;
    }

    out_status->tx_bytes     = sess->tx_bytes;
    out_status->rx_bytes     = sess->rx_bytes;
    out_status->echo_enabled = sess->at.active.echo_enabled;
    out_status->verbose_mode = sess->at.active.verbose_mode;
    out_status->dcd_mode     = sess->at.active.dcd_mode;
    out_status->dtr_mode     = sess->at.active.dtr_mode;
}

void modem_oled_render_frame(modem_oled_fb_t *fb, const modem_oled_status_t *status)
{
    if (!fb || !status) {
        return;
    }
    modem_oled_clear(fb);

    /* =====================================================================
     * 1. Top Bar (12 px: y = 0..11)
     *    Signal bars (x=0..6) + IP/Wi-Fi + Active DTE Port + DTE Baud Rate
     * ===================================================================== */
    modem_oled_draw_signal_bars(fb, 0, 1, status->wifi_rssi_dbm, status->wifi_connected);

    const char *net_str = "NO WIFI";
    if (status->wifi_connected) {
        if (status->wifi_ip[0] != '\0') {
            net_str = status->wifi_ip;
        } else if (status->wifi_ssid[0] != '\0') {
            net_str = status->wifi_ssid;
        } else {
            net_str = "WIFI OK";
        }
    }

    const char *port_str = modem_port_name(status->active_port);
    char baud_str[12];
    if (strlen(net_str) + 1 + strlen(port_str) + 7 <= 20) {
        snprintf(baud_str, sizeof(baud_str), "%u", (unsigned)status->dte_baud);
    } else if (status->dte_baud >= 100000) {
        snprintf(baud_str, sizeof(baud_str), "%uk", (unsigned)(status->dte_baud / 1000u));
    } else {
        snprintf(baud_str, sizeof(baud_str), "%u", (unsigned)status->dte_baud);
    }

    char top_line[64];
    snprintf(top_line, sizeof(top_line), "%s %s %s", net_str, port_str, baud_str);
    modem_oled_draw_str(fb, 8, 1, top_line, 1, false);
    modem_oled_draw_hline(fb, 0, 11, MODEM_OLED_WIDTH, true);

    /* =====================================================================
     * 2. Center Zone (36 px: y = 12..47)
     *    - Status Banner (y = 14)
     *    - Remote BBS Hostname:Port or SSID/Listen Port (y = 25)
     *    - Call Duration Timer HH:MM:SS (y = 36)
     * ===================================================================== */
    char banner[64];
    switch (status->state) {
    case MODEM_STATE_DIALING:
        snprintf(banner, sizeof(banner), "DIALING...");
        break;
    case MODEM_STATE_RINGING:
        snprintf(banner, sizeof(banner), "RINGING");
        break;
    case MODEM_STATE_HANDSHAKING:
        snprintf(banner, sizeof(banner), "TRAINING %s", short_mod_tag(status->modulation));
        break;
    case MODEM_STATE_ONLINE:
        if (status->tls_active) {
            snprintf(banner, sizeof(banner), "ONLINE %u TLS", (unsigned)status->dce_bps);
        } else {
            snprintf(banner, sizeof(banner), "ONLINE %u", (unsigned)status->dce_bps);
        }
        break;
    case MODEM_STATE_ONLINE_COMMAND:
        snprintf(banner, sizeof(banner), "ONLINE CMD %u", (unsigned)status->dce_bps);
        break;
    case MODEM_STATE_COMMAND:
    default:
        snprintf(banner, sizeof(banner), "%s", status->off_hook ? "OFF-HOOK" : "READY");
        break;
    }
    modem_oled_draw_str(fb, 0, 14, banner, 1, false);

    char target_line[64];
    if (status->remote_host[0] != '\0' && status->state != MODEM_STATE_COMMAND) {
        snprintf(target_line, sizeof(target_line), "%.15s:%u",
                 status->remote_host, (unsigned)status->remote_port);
    } else if (status->wifi_ssid[0] != '\0') {
        snprintf(target_line, sizeof(target_line), "SSID:%.10s :%u",
                 status->wifi_ssid, (unsigned)status->listen_port);
    } else {
        snprintf(target_line, sizeof(target_line), "LISTEN PORT :%u",
                 (unsigned)status->listen_port);
    }
    modem_oled_draw_str(fb, 0, 25, target_line, 1, false);

    uint32_t dur = status->call_duration_sec;
    uint32_t hh  = dur / 3600u;
    uint32_t mm  = (dur % 3600u) / 60u;
    uint32_t ss  = dur % 60u;
    char timer_line[64];
    snprintf(timer_line, sizeof(timer_line), "TIME %02u:%02u:%02u",
             (unsigned)(hh % 100u), (unsigned)mm, (unsigned)ss);
    modem_oled_draw_str(fb, 0, 36, timer_line, 1, false);
    modem_oled_draw_hline(fb, 0, 47, MODEM_OLED_WIDTH, true);

    /* =====================================================================
     * 3. Bottom Bar (16 px: y = 48..63)
     *    - Row 1 (y = 49): Live TX / RX byte counters
     *    - Row 2 (y = 57): Active profile summary (V.34 33.6k|E1V1&C1&D2)
     * ===================================================================== */
    char count_line[64];
    snprintf(count_line, sizeof(count_line), "TX:%llu RX:%llu",
             (unsigned long long)status->tx_bytes,
             (unsigned long long)status->rx_bytes);
    modem_oled_draw_str(fb, 0, 49, count_line, 1, false);

    char prof_line[64];
    snprintf(prof_line, sizeof(prof_line), "%s %s|E%uV%u&C%u&D%u",
             short_mod_tag(status->modulation),
             short_speed_tag(status->dce_bps),
             status->echo_enabled ? 1u : 0u,
             status->verbose_mode ? 1u : 0u,
             (unsigned)(status->dcd_mode & 1u),
             (unsigned)(status->dtr_mode & 3u));
    modem_oled_draw_str(fb, 0, 57, prof_line, 1, false);
}

size_t modem_oled_build_init_packet(modem_oled_ctrl_t ctrl, uint8_t *out_buf, size_t buf_max)
{
    /*
     * Standard 128x64 I2C initialization sequence for SSD1306 (0.96") and SH1106 (1.3"):
     * Prefixed by I2C control byte 0x00 (Co=0, D/C#=0: stream of command bytes).
     */
    static const uint8_t init_seq[] = {
        0x00,       /* Control byte: Command stream */
        0xAE,       /* Display OFF */
        0xD5, 0x80, /* Set Display Clock Divide Ratio / Oscillator Frequency */
        0xA8, 0x3F, /* Set Multiplex Ratio = 63 (64MUX) */
        0xD3, 0x00, /* Set Display Offset = 0 */
        0x40,       /* Set Display Start Line = 0 */
        0x8D, 0x14, /* Charge Pump Setting: Enable internal charge pump (SSD1306) */
        0xAD, 0x8B, /* DC-DC Control Mode: Enable internal DC-DC (SH1106) */
        0x20, 0x02, /* Set Memory Addressing Mode = Page Addressing Mode */
        0xA1,       /* Set Segment Re-map (column 127 mapped to SEG0) */
        0xC8,       /* Set COM Output Scan Direction (remapped COM[N-1] to COM0) */
        0xDA, 0x12, /* Set COM Pins Hardware Configuration (alternative COM pin config) */
        0x81, 0xCF, /* Set Contrast Control = 0xCF */
        0xD9, 0xF1, /* Set Pre-charge Period */
        0xDB, 0x40, /* Set VCOMH Deselect Level */
        0xA4,       /* Entire Display ON (resume to RAM content display) */
        0xA6,       /* Set Normal Display (non-inverted) */
        0xAF        /* Display ON */
    };
    (void)ctrl;
    if (!out_buf || buf_max < sizeof(init_seq)) {
        return 0;
    }
    memcpy(out_buf, init_seq, sizeof(init_seq));
    return sizeof(init_seq);
}

size_t modem_oled_build_page_cmd(modem_oled_ctrl_t ctrl, uint8_t page, uint8_t out_cmd[4])
{
    if (!out_cmd || page >= MODEM_OLED_PAGES) {
        return 0;
    }
    /* SH1106 has a 132-column controller with the 128-pixel glass centered at column offset 2 */
    uint8_t col_offset = (ctrl == MODEM_OLED_CTRL_SH1106) ? 2u : 0u;
    out_cmd[0] = 0x00;                                    /* Control byte: Command stream */
    out_cmd[1] = (uint8_t)(0xB0u | (page & 0x07u));       /* Set Page Start Address (0xB0..0xB7) */
    out_cmd[2] = (uint8_t)(0x00u | (col_offset & 0x0Fu)); /* Set Lower Column Start Address */
    out_cmd[3] = (uint8_t)(0x10u | ((col_offset >> 4) & 0x0Fu)); /* Set Higher Column Start Address */
    return 4;
}

size_t modem_oled_build_page_data(const modem_oled_fb_t *fb,
                                  uint8_t page,
                                  uint8_t out_data[1 + MODEM_OLED_WIDTH])
{
    if (!fb || !out_data || page >= MODEM_OLED_PAGES) {
        return 0;
    }
    out_data[0] = 0x40; /* Control byte: GDDRAM Data stream (Co=0, D/C#=1) */
    memcpy(&out_data[1],
           &fb->pixels[(size_t)page * MODEM_OLED_WIDTH],
           MODEM_OLED_WIDTH);
    return 1 + MODEM_OLED_WIDTH;
}
