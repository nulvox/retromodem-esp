#include "modem_at.h"
#include "modem_pins.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>

static int ascii_strncasecmp(const char *a, const char *b, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        int ca = toupper((unsigned char)a[i]);
        int cb = toupper((unsigned char)b[i]);
        if (ca != cb || ca == '\0') {
            return ca - cb;
        }
    }
    return 0;
}

bool modem_is_valid_dte_baud(uint32_t baud)
{
    switch (baud) {
    case 300:
    case 1200:
    case 2400:
    case 4800:
    case 9600:
    case 19200:
    case 38400:
    case 57600:
    case 115200:
    case 230400:
        return true;
    default:
        return false;
    }
}

uint32_t modem_autobaud_detect_from_pulse_us(uint32_t low_pulse_us)
{
    /*
     * In 8N1 ASCII, 'A' (0x41 = 0b01000001) and 'a' (0x61 = 0b01100001) both have LSB (bit 0) = 1.
     * Thus the start bit (logic 0) is immediately followed by bit 0 (logic 1), producing an
     * isolated low pulse of exactly 1 bit-period: T_bit = 1,000,000 / baud (in microseconds).
     * Match against the 10 supported DTE baud rates within a +/- 18% tolerance window.
     */
    static const uint32_t rates[] = {
        300, 1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200, 230400
    };
    if (low_pulse_us < 3 || low_pulse_us > 4000) {
        return 0;
    }
    for (size_t i = 0; i < sizeof(rates) / sizeof(rates[0]); i++) {
        /* Target pulse in nanoseconds to avoid integer truncation at 115200/230400 */
        uint32_t nominal_ns = 1000000000u / rates[i];
        uint32_t min_ns     = (nominal_ns * 82u) / 100u;
        uint32_t max_ns     = (nominal_ns * 118u) / 100u;
        uint32_t meas_ns    = low_pulse_us * 1000u;
        if (meas_ns >= min_ns && meas_ns <= max_ns) {
            return rates[i];
        }
    }
    return 0;
}

void modem_apply_dip_switches(modem_profile_t *prof, uint8_t sw_mask)
{
    if (!prof) {
        return;
    }
    /* SW1: DTR behavior (ON = AT&D2 normal, OFF = AT&D0 ignore DTR) */
    prof->dtr_mode     = (sw_mask & MODEM_DIP_SW1_DTR_NORMAL)  ? 2 : 0;
    /* SW2: Result codes (ON = ATV1 verbose, OFF = ATV0 numeric) */
    prof->verbose_mode = (sw_mask & MODEM_DIP_SW2_VERBOSE)     ? true : false;
    /* SW3: Display result codes (ON = ATQ0 enabled, OFF = ATQ1 quiet) */
    prof->quiet_mode   = (sw_mask & MODEM_DIP_SW3_ENABLE_RES)  ? false : true;
    /* SW4: Command mode echo (ON = ATE1 echo, OFF = ATE0 no echo) */
    prof->echo_enabled = (sw_mask & MODEM_DIP_SW4_ECHO)        ? true : false;
    /* SW5: Auto-Answer (ON = ATS0=1, OFF = ATS0=0) */
    prof->sregs[SREG_AUTO_ANSWER_RINGS] =
                         (sw_mask & MODEM_DIP_SW5_AUTO_ANSWER) ? 1 : 0;
    /* SW6: Carrier Detect (ON = AT&C1 normal, OFF = AT&C0 forced ON) */
    prof->dcd_mode     = (sw_mask & MODEM_DIP_SW6_DCD_NORMAL)  ? 1 : 0;
    /* SW7: Telnet vs Raw TCP (ON = AT$NET=1, OFF = AT$NET=0) */
    prof->telnet_mode  = (sw_mask & MODEM_DIP_SW7_TELNET_MODE) ? true : false;
    /* SW8: Era Speed Quick-Select (ON = Keep profile default, OFF = Force 2400 bps V.22bis) */
    if ((sw_mask & MODEM_DIP_SW8_PROFILE_SPEED) == 0) {
        prof->sregs[SREG_LINE_SPEED_CODE] = 5;
    }
}

size_t modem_format_legacy_pnp_id(char *out_buf, size_t buf_max)
{
    /*
     * Microsoft / Hayes Legacy Plug-and-Play External COM Device Specification (1995):
     *   '(' + 0x01 (Rev 1.00) + "USR0034" (EISA ID) + "\MODEM" + "\PNP0501" +
     *   "\USRobotics Courier V.Everything" + 2-hex-digit checksum + ')'
     */
    static const char body[] = "(1USR0034\\MODEM\\PNP0501\\USRobotics Courier V.Everything";
    if (!out_buf || buf_max < sizeof(body) + 4) {
        return 0;
    }
    uint8_t sum = 0;
    for (size_t i = 0; i < sizeof(body) - 1; i++) {
        sum = (uint8_t)(sum + (uint8_t)body[i]);
    }
    int n = snprintf(out_buf, buf_max, "%s%02X)\r\n", body, (unsigned)sum);
    return (n > 0) ? (size_t)n : 0;
}

void modem_profile_load_factory(modem_profile_t *prof)
{
    if (!prof) {
        return;
    }
    memset(prof, 0, sizeof(*prof));
    prof->echo_enabled     = true;              /* ATE1 */
    prof->quiet_mode       = false;             /* ATQ0 */
    prof->verbose_mode     = true;              /* ATV1 */
    prof->extend_result_x  = 4;                 /* ATX4 */
    prof->speaker_volume   = 2;                 /* ATL2 */
    prof->speaker_mode     = 1;                 /* ATM1 */
    prof->dcd_mode         = 1;                 /* AT&C1 */
    prof->dtr_mode         = 2;                 /* AT&D2 */
    prof->dsr_mode         = 0;                 /* AT&S0 */
    prof->flow_control     = MODEM_FLOW_RTSCTS; /* AT&K3 */
    prof->telnet_mode      = true;              /* AT$NET=1 */
    prof->eu_call_progress = false;
    prof->auto_baud        = false;             /* AT$ABAUD=0 */
    prof->pnp_enabled      = true;              /* AT$PNP=1 */
    prof->tls_enabled      = false;             /* AT$TLS=0 */
    prof->tls_verify       = false;             /* AT$TLSVFY=0 */
    prof->port_mode        = MODEM_PORT_AUTO;   /* AT$PORT=AUTO */
    prof->listen_port      = 23;
    prof->dte_baud         = 115200;

    prof->sregs[SREG_AUTO_ANSWER_RINGS]  = 0;
    prof->sregs[SREG_RING_COUNTER]       = 0;
    prof->sregs[SREG_ESCAPE_CHAR]        = '+';
    prof->sregs[SREG_CR_CHAR]            = '\r';
    prof->sregs[SREG_LF_CHAR]            = '\n';
    prof->sregs[SREG_BS_CHAR]            = '\b';
    prof->sregs[SREG_DIALTONE_WAIT_SEC]  = 2;
    prof->sregs[SREG_CARRIER_WAIT_SEC]   = 60;
    prof->sregs[SREG_COMMA_PAUSE_SEC]    = 2;
    prof->sregs[SREG_CD_RESPONSE_TENTHS] = 6;
    prof->sregs[SREG_CD_LOSS_TENTHS]     = 14;
    prof->sregs[SREG_DTMF_DURATION_MS]   = 70;
    prof->sregs[SREG_ESCAPE_GUARD_20MS]  = 50;  /* 50 * 20ms = 1000ms */
    prof->sregs[SREG_LINE_SPEED_CODE]    = 13;  /* Default V.34 33600 bps */
}

void modem_at_init(modem_at_t *at, const modem_at_callbacks_t *cb, void *user_ctx)
{
    if (!at) {
        return;
    }
    memset(at, 0, sizeof(*at));
    modem_profile_load_factory(&at->active);
    modem_profile_load_factory(&at->stored[0]);
    modem_profile_load_factory(&at->stored[1]);
    if (cb) {
        at->cb = *cb;
    }
    at->user_ctx = user_ctx;
    at->state = MODEM_STATE_COMMAND;
}

static void at_tx_raw(modem_at_t *at, const char *str, size_t len)
{
    if (at && at->cb.emit_tx && str && len > 0) {
        at->cb.emit_tx(at->user_ctx, str, len);
    }
}

static void at_tx_str(modem_at_t *at, const char *str)
{
    if (str) {
        at_tx_raw(at, str, strlen(str));
    }
}

static void at_tx_crlf(modem_at_t *at)
{
    char eol[2] = {
        (char)at->active.sregs[SREG_CR_CHAR],
        (char)at->active.sregs[SREG_LF_CHAR]
    };
    at_tx_raw(at, eol, 2);
}

modem_modulation_t modem_at_get_modulation(const modem_at_t *at)
{
    if (!at) {
        return MODEM_MOD_V34_33600;
    }
    switch (at->active.sregs[SREG_LINE_SPEED_CODE]) {
    case 1:  return MODEM_MOD_BELL103;
    case 2:  return MODEM_MOD_V21;
    case 3:  return MODEM_MOD_BELL212A;
    case 4:  return MODEM_MOD_V22;
    case 5:  return MODEM_MOD_V22BIS;
    case 6:  return MODEM_MOD_V32_4800;
    case 9:  return MODEM_MOD_V32_9600;
    case 10: return MODEM_MOD_V32BIS_14400;
    case 12: return MODEM_MOD_V34_28800;
    case 13: return MODEM_MOD_V34_33600;
    case 0:
    case 14: return MODEM_MOD_V90_56000;
    default: return MODEM_MOD_V34_33600;
    }
}

uint32_t modem_at_get_target_bps(const modem_at_t *at)
{
    switch (modem_at_get_modulation(at)) {
    case MODEM_MOD_BELL103:
    case MODEM_MOD_V21:          return 300;
    case MODEM_MOD_BELL212A:
    case MODEM_MOD_V22:          return 1200;
    case MODEM_MOD_V22BIS:       return 2400;
    case MODEM_MOD_V32_4800:     return 4800;
    case MODEM_MOD_V32_9600:     return 9600;
    case MODEM_MOD_V32BIS_14400: return 14400;
    case MODEM_MOD_V34_28800:    return 28800;
    case MODEM_MOD_V34_33600:    return 33600;
    case MODEM_MOD_AUTO_V90:
    case MODEM_MOD_V90_56000:
    default:                     return 56000;
    }
}

const char *modem_modulation_name(modem_modulation_t mod)
{
    switch (mod) {
    case MODEM_MOD_BELL103:      return "Bell 103";
    case MODEM_MOD_V21:          return "ITU-T V.21";
    case MODEM_MOD_BELL212A:     return "Bell 212A";
    case MODEM_MOD_V22:          return "ITU-T V.22";
    case MODEM_MOD_V22BIS:       return "ITU-T V.22bis";
    case MODEM_MOD_V32_4800:     return "ITU-T V.32 (4800)";
    case MODEM_MOD_V32_9600:     return "ITU-T V.32 (9600)";
    case MODEM_MOD_V32BIS_14400: return "ITU-T V.32bis";
    case MODEM_MOD_V34_28800:    return "ITU-T V.34 (28.8k)";
    case MODEM_MOD_V34_33600:    return "ITU-T V.34 (33.6k)";
    case MODEM_MOD_AUTO_V90:
    case MODEM_MOD_V90_56000:
    default:                     return "ITU-T V.90 (56k)";
    }
}

const char *modem_port_name(modem_port_t port)
{
    switch (port) {
    case MODEM_PORT_RS232: return "RS232";
    case MODEM_PORT_USB:   return "USB";
    case MODEM_PORT_AUTO:
    default:               return "AUTO";
    }
}

void modem_at_emit_result(modem_at_t *at, modem_result_t res, uint32_t connect_bps)
{
    if (!at || res == MODEM_RES_NONE || at->active.quiet_mode) {
        return;
    }

    char buf[64];

    if (at->active.verbose_mode) {
        /* Verbose ATV1 format: <CR><LF><TEXT><CR><LF> */
        at_tx_crlf(at);
        switch (res) {
        case MODEM_RES_OK:
            snprintf(buf, sizeof(buf), "OK");
            break;
        case MODEM_RES_CONNECT:
            if (at->active.extend_result_x == 0 || connect_bps <= 300) {
                snprintf(buf, sizeof(buf), "CONNECT");
            } else {
                snprintf(buf, sizeof(buf), "CONNECT %u", (unsigned)connect_bps);
            }
            break;
        case MODEM_RES_RING:
            snprintf(buf, sizeof(buf), "RING");
            break;
        case MODEM_RES_NO_CARRIER:
            snprintf(buf, sizeof(buf), "NO CARRIER");
            break;
        case MODEM_RES_ERROR:
            snprintf(buf, sizeof(buf), "ERROR");
            break;
        case MODEM_RES_CONNECT_1200:
            snprintf(buf, sizeof(buf), "CONNECT 1200");
            break;
        case MODEM_RES_NO_DIALTONE:
            snprintf(buf, sizeof(buf),
                     (at->active.extend_result_x >= 2) ? "NO DIALTONE" : "NO CARRIER");
            break;
        case MODEM_RES_BUSY:
            snprintf(buf, sizeof(buf),
                     (at->active.extend_result_x >= 3) ? "BUSY" : "NO CARRIER");
            break;
        case MODEM_RES_NO_ANSWER:
            snprintf(buf, sizeof(buf), "NO ANSWER");
            break;
        default:
            return;
        }
        at_tx_str(at, buf);
        at_tx_crlf(at);
    } else {
        /* Numeric ATV0 format: <CODE><CR> */
        char cr = (char)at->active.sregs[SREG_CR_CHAR];
        snprintf(buf, sizeof(buf), "%u%c", (unsigned)res, cr);
        at_tx_str(at, buf);
    }
}

static uint32_t parse_uint(const char **p, uint32_t default_val, bool *had_digits)
{
    uint32_t val = 0;
    bool found = false;
    while (**p && isdigit((unsigned char)**p)) {
        val = (val * 10u) + (uint32_t)(**p - '0');
        (*p)++;
        found = true;
    }
    if (had_digits) {
        *had_digits = found;
    }
    return found ? val : default_val;
}

static bool is_phonebook_slot_token(const char *s)
{
    if (!s || (s[0] != 'S' && s[0] != 's')) {
        return false;
    }
    const char *q = s + 1;
    if (*q == '=') {
        q++;
    }
    if (!isdigit((unsigned char)*q)) {
        return false;
    }
    while (isdigit((unsigned char)*q)) {
        q++;
    }
    while (*q == ' ' || *q == ';') {
        q++;
    }
    return (*q == '\0');
}

static void parse_host_and_port(const char *raw_target,
                                char *host_out,
                                size_t host_max,
                                uint16_t *port_out,
                                bool default_tls)
{
    *port_out = default_tls ? 992 : 23;
    if (!raw_target || !host_out || host_max == 0) {
        return;
    }

    /* Skip leading whitespace or dial modifiers (W, @, ,) */
    while (*raw_target && (*raw_target == ' ' || *raw_target == ',' ||
                           *raw_target == 'W' || *raw_target == 'w' || *raw_target == '@')) {
        raw_target++;
    }

    const char *colon = strrchr(raw_target, ':');
    size_t hlen = colon ? (size_t)(colon - raw_target) : strlen(raw_target);
    if (hlen >= host_max) {
        hlen = host_max - 1;
    }
    memcpy(host_out, raw_target, hlen);
    host_out[hlen] = '\0';

    /* Strip trailing semicolon or spaces if present */
    while (hlen > 0 && (host_out[hlen - 1] == ';' || host_out[hlen - 1] == ' ')) {
        host_out[--hlen] = '\0';
    }

    if (colon && isdigit((unsigned char)colon[1])) {
        long p = strtol(colon + 1, NULL, 10);
        if (p > 0 && p <= 65535) {
            *port_out = (uint16_t)p;
        }
    }
}

static void dump_active_configuration(modem_at_t *at)
{
    char line[160];
    at_tx_crlf(at);
    at_tx_str(at, "ACTIVE PROFILE:");
    at_tx_crlf(at);

    snprintf(line, sizeof(line),
             "E%u Q%u V%u X%u L%u M%u &C%u &D%u &K%u &S%u $NET=%u $LISTEN=%u $BAUD=%u $PORT=%s $TLS=%u $TLSVFY=%u",
             at->active.echo_enabled ? 1u : 0u,
             at->active.quiet_mode ? 1u : 0u,
             at->active.verbose_mode ? 1u : 0u,
             (unsigned)at->active.extend_result_x,
             (unsigned)at->active.speaker_volume,
             (unsigned)at->active.speaker_mode,
             (unsigned)at->active.dcd_mode,
             (unsigned)at->active.dtr_mode,
             (unsigned)at->active.flow_control,
             (unsigned)at->active.dsr_mode,
             at->active.telnet_mode ? 1u : 0u,
             (unsigned)at->active.listen_port,
             (unsigned)at->active.dte_baud,
             modem_port_name(at->active.port_mode),
             at->active.tls_enabled ? 1u : 0u,
             at->active.tls_verify ? 1u : 0u);
    at_tx_str(at, line);
    at_tx_crlf(at);

    snprintf(line, sizeof(line),
             "S00:%03u S01:%03u S02:%03u S03:%03u S04:%03u S05:%03u S06:%03u S07:%03u",
             at->active.sregs[0], at->active.sregs[1], at->active.sregs[2], at->active.sregs[3],
             at->active.sregs[4], at->active.sregs[5], at->active.sregs[6], at->active.sregs[7]);
    at_tx_str(at, line);
    at_tx_crlf(at);

    snprintf(line, sizeof(line),
             "S08:%03u S09:%03u S10:%03u S11:%03u S12:%03u S37:%03u (%s @ %u bps)",
             at->active.sregs[8], at->active.sregs[9], at->active.sregs[10],
             at->active.sregs[11], at->active.sregs[12], at->active.sregs[37],
             modem_modulation_name(modem_at_get_modulation(at)),
             (unsigned)modem_at_get_target_bps(at));
    at_tx_str(at, line);
    at_tx_crlf(at);

    for (int i = 0; i < MODEM_PHONEBOOK_SLOTS; i++) {
        if (at->phonebook[i][0] != '\0') {
            snprintf(line, sizeof(line), "TELEPHONE %d: %s", i, at->phonebook[i]);
            at_tx_str(at, line);
            at_tx_crlf(at);
        }
    }
}

modem_result_t modem_at_execute_line(modem_at_t *at, const char *line)
{
    if (!at || !line) {
        return MODEM_RES_ERROR;
    }

    const char *p = line;
    while (*p == ' ' || *p == '\t') {
        p++;
    }

    /* Handle A/ (repeat last command line) */
    if ((p[0] == 'A' || p[0] == 'a') && p[1] == '/') {
        if (at->last_cmd[0] == '\0') {
            modem_at_emit_result(at, MODEM_RES_OK, 0);
            return MODEM_RES_OK;
        }
        p = at->last_cmd + 2;
    } else {
        /* Require AT prefix */
        if (toupper((unsigned char)p[0]) != 'A' || toupper((unsigned char)p[1]) != 'T') {
            return MODEM_RES_NONE;
        }
        /* Save in repeat buffer */
        strncpy(at->last_cmd, p, sizeof(at->last_cmd) - 1);
        at->last_cmd[sizeof(at->last_cmd) - 1] = '\0';
        p += 2;
    }

    modem_result_t final_res = MODEM_RES_OK;
    bool baud_change_pending = false;
    uint32_t pending_dte_baud = 0;

    while (*p != '\0') {
        while (*p == ' ' || *p == '\t') {
            p++;
        }
        if (*p == '\0') {
            break;
        }

        char cmd = (char)toupper((unsigned char)*p++);
        bool had_digits = false;
        uint32_t val = 0;

        switch (cmd) {
        case 'A': /* ATA: Manual Answer */
            if (at->cb.on_answer) {
                if (!at->cb.on_answer(at->user_ctx)) {
                    final_res = MODEM_RES_NO_CARRIER;
                } else {
                    return MODEM_RES_NONE; /* CONNECT emitted after handshake finishes */
                }
            }
            break;

        case 'D': { /* ATD[T|P|R|S][S<n>]<target> */
            bool pulse = false;
            bool raw_override = false;
            bool tls_override = false;
            const char *target = NULL;

            while (*p == ' ' || *p == 'T' || *p == 't' || *p == 'P' || *p == 'p' ||
                   *p == 'R' || *p == 'r' || *p == 'S' || *p == 's') {
                char mod = (char)toupper((unsigned char)*p);
                if (mod == 'S' && is_phonebook_slot_token(p)) {
                    break;
                }
                if (mod == 'P') pulse = true;
                if (mod == 'R') raw_override = true;
                if (mod == 'S') tls_override = true;
                p++;
            }

            if (is_phonebook_slot_token(p) || (*p == '=' && isdigit((unsigned char)p[1]))) {
                if (toupper((unsigned char)*p) == 'S') p++;
                if (*p == '=') p++;
                uint32_t slot = parse_uint(&p, 0, &had_digits);
                if (!had_digits || slot >= MODEM_PHONEBOOK_SLOTS || at->phonebook[slot][0] == '\0') {
                    modem_at_emit_result(at, MODEM_RES_ERROR, 0);
                    return MODEM_RES_ERROR;
                }
                target = at->phonebook[slot];
                p += strlen(p);
            } else {
                target = p;
                /* Dial consumes remainder of command line */
                p += strlen(p);
            }

            bool use_tls = tls_override || at->active.tls_enabled;
            char host[96];
            uint16_t port = use_tls ? 992 : 23;
            parse_host_and_port(target, host, sizeof(host), &port, use_tls);
            if (host[0] == '\0') {
                modem_at_emit_result(at, MODEM_RES_ERROR, 0);
                return MODEM_RES_ERROR;
            }

            if (at->cb.on_dial) {
                if (at->cb.on_dial(at->user_ctx, host, port, pulse, raw_override, use_tls)) {
                    return MODEM_RES_NONE; /* Async call progress + handshake started */
                } else {
                    modem_at_emit_result(at, MODEM_RES_NO_CARRIER, 0);
                    return MODEM_RES_NO_CARRIER;
                }
            }
            break;
        }

        case 'E': /* ATE0 / ATE1 */
            val = parse_uint(&p, 1, &had_digits);
            if (val > 1) {
                modem_at_emit_result(at, MODEM_RES_ERROR, 0);
                return MODEM_RES_ERROR;
            }
            at->active.echo_enabled = (val == 1);
            break;

        case 'H': /* ATH0 / ATH1 */
            val = parse_uint(&p, 0, &had_digits);
            if (val > 1) {
                modem_at_emit_result(at, MODEM_RES_ERROR, 0);
                return MODEM_RES_ERROR;
            }
            if (at->cb.on_hangup) {
                at->cb.on_hangup(at->user_ctx, val == 1);
            }
            at->state = MODEM_STATE_COMMAND;
            if (val == 0 && at->active.port_mode == MODEM_PORT_AUTO) {
                at->locked_port = MODEM_PORT_AUTO;
            }
            break;

        case 'I': { /* ATI0..ATI7 */
            val = parse_uint(&p, 0, &had_digits);
            char info[160];
            at_tx_crlf(at);
            switch (val) {
            case 0:
                at_tx_str(at, "ESP32-S3 USRobotics/Hayes RetroModem 56000");
                at_tx_crlf(at);
                break;
            case 1:
                at_tx_str(at, "C7A9");
                at_tx_crlf(at);
                break;
            case 2:
                at_tx_str(at, "OK");
                at_tx_crlf(at);
                break;
            case 3:
                at_tx_str(at, "RetroModem-ESP v1.0.0 (24kHz ITU-T DSP Engine)");
                at_tx_crlf(at);
                break;
            case 4:
                dump_active_configuration(at);
                break;
            case 5:
            case 6:
            case 7:
                if (at->cb.on_wifi_status) {
                    info[0] = '\0';
                    at->cb.on_wifi_status(at->user_ctx, info, sizeof(info));
                    at_tx_str(at, info);
                    at_tx_crlf(at);
                } else {
                    snprintf(info, sizeof(info), "SSID: %s | Mod: %s",
                             at->wifi_ssid[0] ? at->wifi_ssid : "<unconfigured>",
                             modem_modulation_name(modem_at_get_modulation(at)));
                    at_tx_str(at, info);
                    at_tx_crlf(at);
                }
                break;
            default:
                modem_at_emit_result(at, MODEM_RES_ERROR, 0);
                return MODEM_RES_ERROR;
            }
            break;
        }

        case 'L': /* ATL0..ATL3: Speaker Volume */
            val = parse_uint(&p, 2, &had_digits);
            if (val > 3) {
                modem_at_emit_result(at, MODEM_RES_ERROR, 0);
                return MODEM_RES_ERROR;
            }
            at->active.speaker_volume = (uint8_t)val;
            break;

        case 'M': /* ATM0..ATM3: Speaker Mode */
            val = parse_uint(&p, 1, &had_digits);
            if (val > 3) {
                modem_at_emit_result(at, MODEM_RES_ERROR, 0);
                return MODEM_RES_ERROR;
            }
            at->active.speaker_mode = (uint8_t)val;
            break;

        case 'O': /* ATO: Return to Online Data Mode */
            (void)parse_uint(&p, 0, &had_digits);
            if (at->state == MODEM_STATE_ONLINE_COMMAND) {
                at->state = MODEM_STATE_ONLINE;
                if (at->cb.on_return_online) {
                    at->cb.on_return_online(at->user_ctx);
                }
                modem_at_emit_result(at, MODEM_RES_CONNECT, modem_at_get_target_bps(at));
                return MODEM_RES_CONNECT;
            } else {
                modem_at_emit_result(at, MODEM_RES_NO_CARRIER, 0);
                return MODEM_RES_NO_CARRIER;
            }

        case 'Q': /* ATQ0 / ATQ1 */
            val = parse_uint(&p, 0, &had_digits);
            if (val > 1) {
                modem_at_emit_result(at, MODEM_RES_ERROR, 0);
                return MODEM_RES_ERROR;
            }
            at->active.quiet_mode = (val == 1);
            break;

        case 'S': { /* ATS<n>? or ATS<n>=<v> */
            uint32_t reg = parse_uint(&p, 0, &had_digits);
            if (!had_digits || reg >= MODEM_SREG_COUNT) {
                modem_at_emit_result(at, MODEM_RES_ERROR, 0);
                return MODEM_RES_ERROR;
            }
            if (*p == '?') {
                p++;
                char sbuf[16];
                at_tx_crlf(at);
                snprintf(sbuf, sizeof(sbuf), "%03u", (unsigned)at->active.sregs[reg]);
                at_tx_str(at, sbuf);
                at_tx_crlf(at);
            } else if (*p == '=') {
                p++;
                uint32_t sval = parse_uint(&p, 0, &had_digits);
                if (!had_digits || sval > 255) {
                    modem_at_emit_result(at, MODEM_RES_ERROR, 0);
                    return MODEM_RES_ERROR;
                }
                at->active.sregs[reg] = (uint8_t)sval;
            } else {
                modem_at_emit_result(at, MODEM_RES_ERROR, 0);
                return MODEM_RES_ERROR;
            }
            break;
        }

        case 'V': /* ATV0 / ATV1 */
            val = parse_uint(&p, 1, &had_digits);
            if (val > 1) {
                modem_at_emit_result(at, MODEM_RES_ERROR, 0);
                return MODEM_RES_ERROR;
            }
            at->active.verbose_mode = (val == 1);
            break;

        case 'X': /* ATX0..ATX4 */
            val = parse_uint(&p, 4, &had_digits);
            if (val > 4) {
                modem_at_emit_result(at, MODEM_RES_ERROR, 0);
                return MODEM_RES_ERROR;
            }
            at->active.extend_result_x = (uint8_t)val;
            break;

        case 'Z': /* ATZ / ATZ0 / ATZ1 */
            val = parse_uint(&p, 0, &had_digits);
            if (val > 1) {
                modem_at_emit_result(at, MODEM_RES_ERROR, 0);
                return MODEM_RES_ERROR;
            }
            if (at->cb.on_hangup) {
                at->cb.on_hangup(at->user_ctx, false);
            }
            if (!at->cb.on_load_profile ||
                !at->cb.on_load_profile(at->user_ctx, (uint8_t)val, &at->active)) {
                at->active = at->stored[val];
            }
            if (at->cb.on_read_dip_switches) {
                uint8_t sw_mask = 0;
                if (at->cb.on_read_dip_switches(at->user_ctx, &sw_mask)) {
                    modem_apply_dip_switches(&at->active, sw_mask);
                }
            }
            baud_change_pending = true;
            pending_dte_baud = at->active.dte_baud;
            at->state = MODEM_STATE_COMMAND;
            at->locked_port = at->active.port_mode;
            break;

        case '&': { /* Ampersand Extended Commands */
            char sub = (char)toupper((unsigned char)*p++);
            switch (sub) {
            case 'C': /* AT&C0 / AT&C1 */
                val = parse_uint(&p, 1, &had_digits);
                if (val > 1) {
                    modem_at_emit_result(at, MODEM_RES_ERROR, 0);
                    return MODEM_RES_ERROR;
                }
                at->active.dcd_mode = (uint8_t)val;
                break;

            case 'D': /* AT&D0..AT&D3 */
                val = parse_uint(&p, 2, &had_digits);
                if (val > 3) {
                    modem_at_emit_result(at, MODEM_RES_ERROR, 0);
                    return MODEM_RES_ERROR;
                }
                at->active.dtr_mode = (uint8_t)val;
                break;

            case 'F': /* AT&F / AT&F0 */
                (void)parse_uint(&p, 0, &had_digits);
                modem_profile_load_factory(&at->active);
                if (at->cb.on_read_dip_switches) {
                    uint8_t sw_mask = 0;
                    if (at->cb.on_read_dip_switches(at->user_ctx, &sw_mask)) {
                        modem_apply_dip_switches(&at->active, sw_mask);
                    }
                }
                baud_change_pending = true;
                pending_dte_baud = at->active.dte_baud;
                at->locked_port = at->active.port_mode;
                break;

            case 'K': /* AT&K0, AT&K3, AT&K4 */
                val = parse_uint(&p, 3, &had_digits);
                if (val != 0 && val != 3 && val != 4) {
                    modem_at_emit_result(at, MODEM_RES_ERROR, 0);
                    return MODEM_RES_ERROR;
                }
                at->active.flow_control = (modem_flow_t)val;
                break;

            case 'S': /* AT&S0 / AT&S1 */
                val = parse_uint(&p, 0, &had_digits);
                if (val > 1) {
                    modem_at_emit_result(at, MODEM_RES_ERROR, 0);
                    return MODEM_RES_ERROR;
                }
                at->active.dsr_mode = (uint8_t)val;
                break;

            case 'V': /* AT&V */
                (void)parse_uint(&p, 0, &had_digits);
                dump_active_configuration(at);
                break;

            case 'W': /* AT&W0 / AT&W1 */
                val = parse_uint(&p, 0, &had_digits);
                if (val > 1) {
                    modem_at_emit_result(at, MODEM_RES_ERROR, 0);
                    return MODEM_RES_ERROR;
                }
                at->stored[val] = at->active;
                if (at->cb.on_save_profile) {
                    at->cb.on_save_profile(at->user_ctx, (uint8_t)val, &at->active);
                }
                break;

            case 'Z': { /* AT&Z<n>=<dial_string> */
                uint32_t slot = parse_uint(&p, 0, &had_digits);
                if (slot >= MODEM_PHONEBOOK_SLOTS || *p != '=') {
                    modem_at_emit_result(at, MODEM_RES_ERROR, 0);
                    return MODEM_RES_ERROR;
                }
                p++;
                strncpy(at->phonebook[slot], p, MODEM_PHONEBOOK_ENTRY_MAX - 1);
                at->phonebook[slot][MODEM_PHONEBOOK_ENTRY_MAX - 1] = '\0';
                if (at->cb.on_save_phonebook) {
                    at->cb.on_save_phonebook(at->user_ctx, (uint8_t)slot, at->phonebook[slot]);
                }
                p += strlen(p);
                break;
            }

            default:
                modem_at_emit_result(at, MODEM_RES_ERROR, 0);
                return MODEM_RES_ERROR;
            }
            break;
        }

        case '+': { /* ITU-T V.250 & Wi-Fi Extended Commands */
            if (ascii_strncasecmp(p, "WIFI=", 5) == 0) {
                p += 5;
                /* Format: AT+WIFI="ssid","pass" */
                char ssid[MODEM_WIFI_SSID_MAX] = {0};
                char pass[MODEM_WIFI_PASS_MAX] = {0};

                if (*p == '"') p++;
                size_t si = 0;
                while (*p && *p != '"' && *p != ',' && si + 1 < sizeof(ssid)) {
                    ssid[si++] = *p++;
                }
                if (*p == '"') p++;
                if (*p == ',') p++;
                if (*p == '"') p++;
                size_t pi = 0;
                while (*p && *p != '"' && pi + 1 < sizeof(pass)) {
                    pass[pi++] = *p++;
                }
                if (*p == '"') p++;

                memcpy(at->wifi_ssid, ssid, sizeof(at->wifi_ssid));
                memcpy(at->wifi_pass, pass, sizeof(at->wifi_pass));
                if (at->cb.on_wifi_connect) {
                    at->cb.on_wifi_connect(at->user_ctx, at->wifi_ssid, at->wifi_pass);
                }
            } else if (ascii_strncasecmp(p, "WIFI?", 5) == 0) {
                p += 5;
                char status[160] = {0};
                at_tx_crlf(at);
                if (at->cb.on_wifi_status) {
                    at->cb.on_wifi_status(at->user_ctx, status, sizeof(status));
                } else {
                    snprintf(status, sizeof(status), "+WIFI: SSID=\"%s\"", at->wifi_ssid);
                }
                at_tx_str(at, status);
                at_tx_crlf(at);
            } else if (ascii_strncasecmp(p, "MS=", 3) == 0) {
                p += 3;
                /* AT+MS=<carrier>,<automode>,<min_rate>,<max_rate> or AT+MS=V32B / V34 / V22B */
                if (ascii_strncasecmp(p, "BELL103", 7) == 0 || ascii_strncasecmp(p, "B103", 4) == 0) {
                    at->active.sregs[SREG_LINE_SPEED_CODE] = 1;
                } else if (ascii_strncasecmp(p, "V21", 3) == 0) {
                    at->active.sregs[SREG_LINE_SPEED_CODE] = 2;
                } else if (ascii_strncasecmp(p, "BELL212", 7) == 0 || ascii_strncasecmp(p, "B212", 4) == 0) {
                    at->active.sregs[SREG_LINE_SPEED_CODE] = 3;
                } else if (ascii_strncasecmp(p, "V22B", 4) == 0) {
                    at->active.sregs[SREG_LINE_SPEED_CODE] = 5;
                } else if (ascii_strncasecmp(p, "V22", 3) == 0) {
                    at->active.sregs[SREG_LINE_SPEED_CODE] = 4;
                } else if (ascii_strncasecmp(p, "V32B", 4) == 0) {
                    at->active.sregs[SREG_LINE_SPEED_CODE] = 10;
                } else if (ascii_strncasecmp(p, "V32", 3) == 0) {
                    at->active.sregs[SREG_LINE_SPEED_CODE] = 9;
                } else if (ascii_strncasecmp(p, "V34", 3) == 0) {
                    at->active.sregs[SREG_LINE_SPEED_CODE] = 13;
                } else if (ascii_strncasecmp(p, "V90", 3) == 0) {
                    at->active.sregs[SREG_LINE_SPEED_CODE] = 14;
                } else {
                    modem_at_emit_result(at, MODEM_RES_ERROR, 0);
                    return MODEM_RES_ERROR;
                }
                p += strlen(p);
            } else if (ascii_strncasecmp(p, "FCLASS=?", 8) == 0) {
                p += 8;
                at_tx_crlf(at);
                at_tx_str(at, "0");
                at_tx_crlf(at);
            } else if (ascii_strncasecmp(p, "FCLASS?", 7) == 0) {
                p += 7;
                at_tx_crlf(at);
                at_tx_str(at, "0");
                at_tx_crlf(at);
            } else if (ascii_strncasecmp(p, "FCLASS=", 7) == 0) {
                p += 7;
                val = parse_uint(&p, 99, &had_digits);
                if (!had_digits || val != 0) {
                    modem_at_emit_result(at, MODEM_RES_ERROR, 0);
                    return MODEM_RES_ERROR;
                }
            } else if (ascii_strncasecmp(p, "GCI?", 4) == 0) {
                p += 4;
                at_tx_crlf(at);
                at_tx_str(at, "+GCI: B5");
                at_tx_crlf(at);
            } else if (ascii_strncasecmp(p, "GCI=?", 5) == 0) {
                p += 5;
                at_tx_crlf(at);
                at_tx_str(at, "+GCI: (B5)");
                at_tx_crlf(at);
            } else {
                modem_at_emit_result(at, MODEM_RES_ERROR, 0);
                return MODEM_RES_ERROR;
            }
            break;
        }

        case '#': { /* Rockwell / USRobotics Voice & Class Query Stubs (AT#CLS) */
            if (ascii_strncasecmp(p, "CLS=?", 5) == 0) {
                p += 5;
                at_tx_crlf(at);
                at_tx_str(at, "0");
                at_tx_crlf(at);
            } else if (ascii_strncasecmp(p, "CLS?", 4) == 0) {
                p += 4;
                at_tx_crlf(at);
                at_tx_str(at, "0");
                at_tx_crlf(at);
            } else if (ascii_strncasecmp(p, "CLS=", 4) == 0) {
                p += 4;
                val = parse_uint(&p, 99, &had_digits);
                if (!had_digits || val != 0) {
                    modem_at_emit_result(at, MODEM_RES_ERROR, 0);
                    return MODEM_RES_ERROR;
                }
            } else {
                modem_at_emit_result(at, MODEM_RES_ERROR, 0);
                return MODEM_RES_ERROR;
            }
            break;
        }

        case '$': { /* RetroModem Dollar Commands: AT$NET, AT$LISTEN, AT$BAUD, AT$ABAUD, AT$PNP */
            if (ascii_strncasecmp(p, "NET=", 4) == 0) {
                p += 4;
                val = parse_uint(&p, 1, &had_digits);
                if (!had_digits || val > 1) {
                    modem_at_emit_result(at, MODEM_RES_ERROR, 0);
                    return MODEM_RES_ERROR;
                }
                at->active.telnet_mode = (val == 1);
            } else if (ascii_strncasecmp(p, "LISTEN=", 7) == 0) {
                p += 7;
                val = parse_uint(&p, 23, &had_digits);
                if (!had_digits || val == 0 || val > 65535) {
                    modem_at_emit_result(at, MODEM_RES_ERROR, 0);
                    return MODEM_RES_ERROR;
                }
                at->active.listen_port = (uint16_t)val;
            } else if (ascii_strncasecmp(p, "BAUD?", 5) == 0) {
                p += 5;
                char bbuf[24];
                at_tx_crlf(at);
                snprintf(bbuf, sizeof(bbuf), "%u", (unsigned)at->active.dte_baud);
                at_tx_str(at, bbuf);
                at_tx_crlf(at);
            } else if (ascii_strncasecmp(p, "BAUD=", 5) == 0) {
                p += 5;
                val = parse_uint(&p, 0, &had_digits);
                if (!had_digits || !modem_is_valid_dte_baud(val)) {
                    modem_at_emit_result(at, MODEM_RES_ERROR, 0);
                    return MODEM_RES_ERROR;
                }
                at->active.dte_baud = val;
                baud_change_pending = true;
                pending_dte_baud = val;
            } else if (ascii_strncasecmp(p, "ABAUD?", 6) == 0) {
                p += 6;
                at_tx_crlf(at);
                at_tx_str(at, at->active.auto_baud ? "1" : "0");
                at_tx_crlf(at);
            } else if (ascii_strncasecmp(p, "ABAUD=", 6) == 0) {
                p += 6;
                val = parse_uint(&p, 0, &had_digits);
                if (!had_digits || val > 1) {
                    modem_at_emit_result(at, MODEM_RES_ERROR, 0);
                    return MODEM_RES_ERROR;
                }
                at->active.auto_baud = (val == 1);
            } else if (ascii_strncasecmp(p, "PNP?", 4) == 0) {
                p += 4;
                at_tx_crlf(at);
                at_tx_str(at, at->active.pnp_enabled ? "1" : "0");
                at_tx_crlf(at);
            } else if (ascii_strncasecmp(p, "PNP=", 4) == 0) {
                p += 4;
                val = parse_uint(&p, 0, &had_digits);
                if (!had_digits || val > 1) {
                    modem_at_emit_result(at, MODEM_RES_ERROR, 0);
                    return MODEM_RES_ERROR;
                }
                at->active.pnp_enabled = (val == 1);
            } else if (ascii_strncasecmp(p, "TLS?", 4) == 0) {
                p += 4;
                at_tx_crlf(at);
                at_tx_str(at, at->active.tls_enabled ? "1" : "0");
                at_tx_crlf(at);
            } else if (ascii_strncasecmp(p, "TLS=", 4) == 0) {
                p += 4;
                val = parse_uint(&p, 0, &had_digits);
                if (!had_digits || val > 1) {
                    modem_at_emit_result(at, MODEM_RES_ERROR, 0);
                    return MODEM_RES_ERROR;
                }
                at->active.tls_enabled = (val == 1);
            } else if (ascii_strncasecmp(p, "TLSVFY?", 7) == 0) {
                p += 7;
                at_tx_crlf(at);
                at_tx_str(at, at->active.tls_verify ? "1" : "0");
                at_tx_crlf(at);
            } else if (ascii_strncasecmp(p, "TLSVFY=", 7) == 0) {
                p += 7;
                val = parse_uint(&p, 0, &had_digits);
                if (!had_digits || val > 1) {
                    modem_at_emit_result(at, MODEM_RES_ERROR, 0);
                    return MODEM_RES_ERROR;
                }
                at->active.tls_verify = (val == 1);
            } else if (ascii_strncasecmp(p, "PORT?", 5) == 0) {
                p += 5;
                at_tx_crlf(at);
                at_tx_str(at, modem_port_name(at->active.port_mode));
                at_tx_crlf(at);
            } else if (ascii_strncasecmp(p, "PORT=", 5) == 0) {
                p += 5;
                if (ascii_strncasecmp(p, "AUTO", 4) == 0) {
                    p += 4;
                    at->active.port_mode = MODEM_PORT_AUTO;
                    if (at->state == MODEM_STATE_COMMAND) {
                        at->locked_port = MODEM_PORT_AUTO;
                    }
                } else if (ascii_strncasecmp(p, "RS232", 5) == 0) {
                    p += 5;
                    at->active.port_mode = MODEM_PORT_RS232;
                    at->locked_port      = MODEM_PORT_RS232;
                } else if (ascii_strncasecmp(p, "USB", 3) == 0) {
                    p += 3;
                    at->active.port_mode = MODEM_PORT_USB;
                    at->locked_port      = MODEM_PORT_USB;
                } else {
                    modem_at_emit_result(at, MODEM_RES_ERROR, 0);
                    return MODEM_RES_ERROR;
                }
            } else {
                modem_at_emit_result(at, MODEM_RES_ERROR, 0);
                return MODEM_RES_ERROR;
            }
            break;
        }

        default:
            modem_at_emit_result(at, MODEM_RES_ERROR, 0);
            return MODEM_RES_ERROR;
        }
    }

    modem_at_emit_result(at, final_res, 0);
    if (baud_change_pending && at->cb.on_set_dte_baud) {
        at->cb.on_set_dte_baud(at->user_ctx, pending_dte_baud);
    }
    return final_res;
}

void modem_at_feed_char(modem_at_t *at, uint8_t ch)
{
    if (!at) {
        return;
    }

    uint8_t cr = at->active.sregs[SREG_CR_CHAR];
    uint8_t lf = at->active.sregs[SREG_LF_CHAR];
    uint8_t bs = at->active.sregs[SREG_BS_CHAR];

    /* Immediate 'A/' repeat-last-command check when buffer holds 'A' or 'a' */
    if (at->cmd_len == 1 && (at->cmd_buf[0] == 'A' || at->cmd_buf[0] == 'a') && ch == '/') {
        if (at->active.echo_enabled) {
            char slash = '/';
            at_tx_raw(at, &slash, 1);
        }
        at->cmd_len = 0;
        at->cmd_buf[0] = '\0';
        modem_at_execute_line(at, "A/");
        return;
    }

    /* Ignore bare LF */
    if (ch == lf) {
        return;
    }

    /* Backspace / Delete editing */
    if (ch == bs || ch == 0x7F) {
        if (at->cmd_len > 0) {
            at->cmd_len--;
            at->cmd_buf[at->cmd_len] = '\0';
            if (at->active.echo_enabled) {
                char bs_seq[3] = { (char)bs, ' ', (char)bs };
                at_tx_raw(at, bs_seq, 3);
            }
        }
        return;
    }

    /* Command termination (<CR>) */
    if (ch == cr) {
        if (at->active.echo_enabled) {
            char c = (char)cr;
            at_tx_raw(at, &c, 1);
        }
        at->cmd_buf[at->cmd_len] = '\0';
        if (at->cmd_len > 0) {
            /* Copy locally before resetting cmd_len in case callback re-enters */
            char line_copy[MODEM_CMD_BUF_MAX];
            memcpy(line_copy, at->cmd_buf, at->cmd_len + 1);
            at->cmd_len = 0;
            at->cmd_buf[0] = '\0';
            modem_at_execute_line(at, line_copy);
        }
        return;
    }

    /* Printable character accumulation */
    if (ch >= 0x20 && ch <= 0x7E) {
        if (at->cmd_len + 1 < MODEM_CMD_BUF_MAX) {
            at->cmd_buf[at->cmd_len++] = (char)ch;
            at->cmd_buf[at->cmd_len] = '\0';
            if (at->active.echo_enabled) {
                char c = (char)ch;
                at_tx_raw(at, &c, 1);
            }
        }
    }
}
