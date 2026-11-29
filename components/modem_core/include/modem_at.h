#ifndef MODEM_AT_H
#define MODEM_AT_H

#include "modem_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct modem_at_s modem_at_t;

/* Platform callbacks invoked by the AT command engine */
typedef struct {
    void (*emit_tx)(void *user_ctx, const char *data, size_t len);
    bool (*on_dial)(void *user_ctx, const char *host, uint16_t port, bool pulse_dial, bool raw_override, bool tls_override);
    bool (*on_answer)(void *user_ctx);
    void (*on_hangup)(void *user_ctx, bool off_hook);
    bool (*on_return_online)(void *user_ctx);
    bool (*on_save_profile)(void *user_ctx, uint8_t profile_idx, const modem_profile_t *prof);
    bool (*on_load_profile)(void *user_ctx, uint8_t profile_idx, modem_profile_t *prof_out);
    bool (*on_save_phonebook)(void *user_ctx, uint8_t slot, const char *entry);
    bool (*on_wifi_connect)(void *user_ctx, const char *ssid, const char *password);
    void (*on_wifi_status)(void *user_ctx, char *status_buf, size_t buf_max);
    void (*on_set_dte_baud)(void *user_ctx, uint32_t new_baud);
    bool (*on_read_dip_switches)(void *user_ctx, uint8_t *sw_mask_out);
} modem_at_callbacks_t;

struct modem_at_s {
    modem_profile_t         active;
    modem_profile_t         stored[2];
    char                    phonebook[MODEM_PHONEBOOK_SLOTS][MODEM_PHONEBOOK_ENTRY_MAX];
    char                    wifi_ssid[MODEM_WIFI_SSID_MAX];
    char                    wifi_pass[MODEM_WIFI_PASS_MAX];

    char                    cmd_buf[MODEM_CMD_BUF_MAX];
    size_t                  cmd_len;
    char                    last_cmd[MODEM_CMD_BUF_MAX];
    bool                    has_a_prefix;

    modem_state_t           state;
    modem_port_t            locked_port;
    modem_at_callbacks_t    cb;
    void                   *user_ctx;
};

void modem_profile_load_factory(modem_profile_t *prof);
void modem_apply_dip_switches(modem_profile_t *prof, uint8_t sw_mask);
bool modem_is_valid_dte_baud(uint32_t baud);
uint32_t modem_autobaud_detect_from_pulse_us(uint32_t low_pulse_us);
size_t modem_format_legacy_pnp_id(char *out_buf, size_t buf_max);
void modem_at_init(modem_at_t *at, const modem_at_callbacks_t *cb, void *user_ctx);

/* Feed raw characters typed by the DTE while in COMMAND or ONLINE_COMMAND state */
void modem_at_feed_char(modem_at_t *at, uint8_t ch);

/* Execute a null-terminated AT command line directly (e.g. "ATE0V1X4&C1&D2S0=0") */
modem_result_t modem_at_execute_line(modem_at_t *at, const char *line);

/* Format and emit a Hayes result code (respects ATQ0/1, ATV0/1, ATX0..4, S3, S4) */
void modem_at_emit_result(modem_at_t *at, modem_result_t res, uint32_t connect_bps);

/* Helpers to map S37 / modulation code to DCE speed in bps and standard name */
modem_modulation_t modem_at_get_modulation(const modem_at_t *at);
uint32_t           modem_at_get_target_bps(const modem_at_t *at);
const char        *modem_modulation_name(modem_modulation_t mod);
const char        *modem_port_name(modem_port_t port);

#ifdef __cplusplus
}
#endif

#endif /* MODEM_AT_H */
