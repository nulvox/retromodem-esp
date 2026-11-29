#ifndef MODEM_OLED_H
#define MODEM_OLED_H

#include "modem_types.h"
#include "modem_session.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MODEM_OLED_WIDTH          128
#define MODEM_OLED_HEIGHT          64
#define MODEM_OLED_PAGES            8
#define MODEM_OLED_FB_SIZE       1024  /* 8 pages * 128 columns */
#define MODEM_OLED_REFRESH_US  100000ULL /* 10 Hz full-frame period = 100,000 us */

/* Supported 128x64 I2C Monochrome OLED Controllers */
typedef enum {
    MODEM_OLED_CTRL_SSD1306 = 0, /* 0.96" 128x64 (column offset 0) */
    MODEM_OLED_CTRL_SH1106  = 1  /* 1.30" 132x64 (column offset 2) */
} modem_oled_ctrl_t;

/* 1024-byte Monochrome Page-Major Framebuffer (8 pages x 128 columns) */
typedef struct {
    uint8_t pixels[MODEM_OLED_FB_SIZE];
} modem_oled_fb_t;

/* Snapshot of Modem Status for 3-Zone Dashboard Rendering */
typedef struct {
    bool                wifi_connected;
    int8_t              wifi_rssi_dbm;
    char                wifi_ssid[MODEM_WIFI_SSID_MAX];
    char                wifi_ip[32];
    modem_port_t        active_port;
    uint32_t            dte_baud;

    modem_state_t       state;
    bool                off_hook;
    bool                tls_active;
    modem_modulation_t  modulation;
    uint32_t            dce_bps;
    char                remote_host[96];
    uint16_t            remote_port;
    uint16_t            listen_port;
    uint32_t            call_duration_sec;

    uint64_t            tx_bytes;
    uint64_t            rx_bytes;
    bool                echo_enabled;
    bool                verbose_mode;
    uint8_t             dcd_mode;
    uint8_t             dtr_mode;
} modem_oled_status_t;

/* Framebuffer & 6x8 Font Primitives */
void           modem_oled_clear(modem_oled_fb_t *fb);
void           modem_oled_set_pixel(modem_oled_fb_t *fb, int x, int y, bool on);
bool           modem_oled_get_pixel(const modem_oled_fb_t *fb, int x, int y);
void           modem_oled_draw_hline(modem_oled_fb_t *fb, int x, int y, int w, bool on);
void           modem_oled_fill_rect(modem_oled_fb_t *fb, int x, int y, int w, int h, bool on);
const uint8_t *modem_oled_glyph_5x7(char c);
void           modem_oled_draw_char(modem_oled_fb_t *fb, int x, int y, char c, uint8_t scale, bool invert);
int            modem_oled_draw_str(modem_oled_fb_t *fb, int x, int y, const char *str, uint8_t scale, bool invert);
void           modem_oled_draw_signal_bars(modem_oled_fb_t *fb, int x, int y, int8_t rssi_dbm, bool connected);

/* Populate status snapshot from a live modem_session_t */
void           modem_oled_from_session(const modem_session_t *sess,
                                       uint64_t now_us,
                                       modem_oled_status_t *out_status);

/* Render the 3-zone 128x64 status dashboard into `fb` */
void           modem_oled_render_frame(modem_oled_fb_t *fb, const modem_oled_status_t *status);

/* Build I2C initialization command stream for SSD1306 or SH1106 (prefixed with 0x00 command control byte) */
size_t         modem_oled_build_init_packet(modem_oled_ctrl_t ctrl, uint8_t *out_buf, size_t buf_max);

/* Build I2C page positioning command packet (0x00 control byte + page/col addr) and data packet (0x40 + 128 bytes) */
size_t         modem_oled_build_page_cmd(modem_oled_ctrl_t ctrl, uint8_t page, uint8_t out_cmd[4]);
size_t         modem_oled_build_page_data(const modem_oled_fb_t *fb,
                                          uint8_t page,
                                          uint8_t out_data[1 + MODEM_OLED_WIDTH]);

#ifdef __cplusplus
}
#endif

#endif /* MODEM_OLED_H */
