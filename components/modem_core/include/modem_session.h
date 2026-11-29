#ifndef MODEM_SESSION_H
#define MODEM_SESSION_H

#include "modem_types.h"
#include "modem_pins.h"
#include "modem_at.h"
#include "modem_escape.h"
#include "modem_telnet.h"
#include "modem_pacer.h"
#include "modem_tls.h"

#ifdef __cplusplus
extern "C" {
#endif

/* USB PSTN Class CDC_NOTIF_SERIAL_STATE (0x20) UART State Bitmap Values */
#define MODEM_USB_NOTIF_SERIAL_STATE    0x20u
#define MODEM_USB_SERIAL_STATE_DCD      (1u << 0) /* bRxCarrier (DCD) */
#define MODEM_USB_SERIAL_STATE_DSR      (1u << 1) /* bTxCarrier (DSR) */
#define MODEM_USB_SERIAL_STATE_RI       (1u << 3) /* bRingSignal (RI) */

typedef enum {
    CALL_STAGE_IDLE = 0,
    CALL_STAGE_DIALING_DIGITS,
    CALL_STAGE_RINGBACK_CONNECTING,
    CALL_STAGE_HANDSHAKING,
    CALL_STAGE_ONLINE,
    CALL_STAGE_FAIL_TONE
} modem_call_stage_t;

/* Snapshot of DCE RS-232 hardware lines, virtual USB CDC state, and front-panel LED bitmask */
typedef struct {
    bool        dtr_in;             /* Input: Host DTR asserted */
    bool        rts_in;             /* Input: Host RTS asserted */
    bool        cts_out;            /* Output: Modem CTS asserted */
    bool        dcd_out;            /* Output: Modem DCD asserted */
    bool        dsr_out;            /* Output: Modem DSR asserted */
    bool        ri_out;             /* Output: Modem RI asserted */
    uint8_t     led_mask;           /* Bitmask of MODEM_LED_BIT_* (WIFI..CD) */
    uint16_t    usb_serial_state;   /* Bitmask of MODEM_USB_SERIAL_STATE_* (DCD/DSR/RI) */
} modem_hw_lines_t;

/* Platform Hardware Abstraction Callbacks for Session Controller */
typedef struct {
    void (*serial_tx)(void *hal_ctx, const uint8_t *data, size_t len);
    void (*serial_tx_port)(void *hal_ctx, modem_port_t port, const uint8_t *data, size_t len);
    void (*usb_serial_state)(void *hal_ctx, uint16_t serial_state_bitmap);
    void (*audio_cmd)(void *hal_ctx, const audio_cmd_t *cmd);
    void (*fsk_push_byte)(void *hal_ctx, bool is_rx, uint8_t byte);
    bool (*save_profile)(void *hal_ctx, uint8_t idx, const modem_profile_t *prof);
    bool (*load_profile)(void *hal_ctx, uint8_t idx, modem_profile_t *prof_out);
    bool (*save_phonebook)(void *hal_ctx, uint8_t slot, const char *entry);
    bool (*wifi_connect)(void *hal_ctx, const char *ssid, const char *password);
    void (*wifi_status)(void *hal_ctx, char *status_buf, size_t buf_max);
    void (*set_dte_baud)(void *hal_ctx, uint32_t new_baud);
    bool (*read_dip_switches)(void *hal_ctx, uint8_t *sw_mask_out);
} modem_session_hal_t;

typedef struct {
    modem_at_t          at;
    modem_escape_t      escape;
    modem_telnet_t      telnet;
    modem_pacer_t       pacer;
    modem_tls_t         tls;
    const char         *tls_ca_pem;

    modem_session_hal_t hal;
    void               *hal_ctx;

    int                 tcp_sock;
    int                 listen_sock;
    uint16_t            bound_listen_port;
    int                 pending_accept_sock;
    uint64_t            last_ring_time_us;
    uint64_t            ring_cadence_us;

    modem_call_stage_t  call_stage;
    char                dial_host[96];
    uint16_t            dial_port;
    bool                dial_pulse;
    bool                dial_raw_override;
    bool                dial_tls;
    bool                answer_handshake;
    modem_result_t      pending_fail_result;

    bool                off_hook;
    bool                carrier_detect;
    bool                ring_indicator;
    bool                wifi_connected;
    int8_t              wifi_rssi_dbm;
    char                wifi_ip_str[32];

    uint64_t            call_connected_us;
    uint64_t            tx_bytes;
    uint64_t            rx_bytes;

    uint64_t            sd_led_off_us;
    uint64_t            rd_led_off_us;
    bool                prev_dtr_active;
    bool                prev_rts_active;
    bool                usb_serial_state_init;
    uint16_t            prev_usb_serial_state;
    modem_hw_lines_t    hw_lines;
} modem_session_t;

void   modem_session_init(modem_session_t *sess, const modem_session_hal_t *hal, void *hal_ctx);
void   modem_session_shutdown(modem_session_t *sess);

/* Format a 10-byte USB CDC-ACM PSTN CDC_NOTIF_SERIAL_STATE (0x20) interrupt packet */
size_t modem_format_usb_cdc_serial_state_notif(uint16_t serial_state_bitmap, uint8_t out_notif[10]);

/* Bind or re-bind the incoming TCP listener socket (pass port=0 to use at.active.listen_port) */
int    modem_session_bind_listener(modem_session_t *sess, uint16_t port, uint16_t *actual_port_out);

/* Feed bytes received from a specific DTE serial port (MODEM_PORT_RS232 or MODEM_PORT_USB) */
void   modem_session_receive_port(modem_session_t *sess,
                                  modem_port_t port,
                                  const uint8_t *data,
                                  size_t len,
                                  uint64_t now_us);

/* Feed bytes received from the default/active local DTE serial port */
void   modem_session_receive_serial(modem_session_t *sess,
                                    const uint8_t *data,
                                    size_t len,
                                    uint64_t now_us);

/* Notify session of a measured RS-232 RXD start-bit pulse width in microseconds (for AT$ABAUD=1) */
bool   modem_session_apply_autobaud_pulse(modem_session_t *sess, uint32_t low_pulse_us);

/* Step call-progress, incoming ring, TIES escape, paced TCP/TLS RX, and dual-port DCE/LED lines */
void   modem_session_step_ports(modem_session_t *sess,
                                uint64_t now_us,
                                bool rs232_dtr,
                                bool rs232_rts,
                                bool usb_dtr,
                                bool usb_rts,
                                bool audio_seq_done);

/* Single-port convenience wrapper around modem_session_step_ports */
void   modem_session_step(modem_session_t *sess,
                          uint64_t now_us,
                          bool dtr_active,
                          bool rts_active,
                          bool audio_seq_done);

#ifdef __cplusplus
}
#endif

#endif /* MODEM_SESSION_H */
