#ifndef MODEM_TYPES_H
#define MODEM_TYPES_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MODEM_SREG_COUNT            40
#define MODEM_PHONEBOOK_SLOTS       10
#define MODEM_PHONEBOOK_ENTRY_MAX   96
#define MODEM_CMD_BUF_MAX          256
#define MODEM_DIAL_STR_MAX         128
#define MODEM_WIFI_SSID_MAX         33
#define MODEM_WIFI_PASS_MAX         65

/* S-Register Symbolic Indices */
enum {
    SREG_AUTO_ANSWER_RINGS  = 0,   /* S0: Rings before auto-answer (0=disabled) */
    SREG_RING_COUNTER       = 1,   /* S1: Current incoming ring counter */
    SREG_ESCAPE_CHAR        = 2,   /* S2: Escape character (default 43 '+') */
    SREG_CR_CHAR            = 3,   /* S3: Carriage return character (default 13) */
    SREG_LF_CHAR            = 4,   /* S4: Line feed character (default 10) */
    SREG_BS_CHAR            = 5,   /* S5: Backspace character (default 8) */
    SREG_DIALTONE_WAIT_SEC  = 6,   /* S6: Wait time for dial tone (default 2s) */
    SREG_CARRIER_WAIT_SEC   = 7,   /* S7: Wait time for carrier (default 60s) */
    SREG_COMMA_PAUSE_SEC    = 8,   /* S8: Duration of ',' pause modifier (default 2s) */
    SREG_CD_RESPONSE_TENTHS = 9,   /* S9: Carrier detect response time (default 6) */
    SREG_CD_LOSS_TENTHS     = 10,  /* S10: Carrier loss disconnect delay (default 14) */
    SREG_DTMF_DURATION_MS   = 11,  /* S11: DTMF duration & spacing in ms (default 70) */
    SREG_ESCAPE_GUARD_20MS  = 12,  /* S12: Escape guard time in 20ms units (default 50 = 1.0s) */
    SREG_LINE_SPEED_CODE    = 37   /* S37: Desired DCE connection speed & modulation code */
};

/* ITU-T / Bell Modulation Standards */
typedef enum {
    MODEM_MOD_AUTO_V90      = 0,   /* Auto / V.90 56000 */
    MODEM_MOD_BELL103       = 1,   /* Bell 103 (300 bps FSK, US) */
    MODEM_MOD_V21           = 2,   /* ITU-T V.21 (300 bps FSK, Intl) */
    MODEM_MOD_BELL212A      = 3,   /* Bell 212A (1200 bps DPSK) */
    MODEM_MOD_V22           = 4,   /* ITU-T V.22 (1200 bps DPSK) */
    MODEM_MOD_V22BIS        = 5,   /* ITU-T V.22bis (2400 bps QAM) */
    MODEM_MOD_V32_4800      = 6,   /* ITU-T V.32 (4800 bps QAM) */
    MODEM_MOD_V32_9600      = 9,   /* ITU-T V.32 (9600 bps Trellis QAM) */
    MODEM_MOD_V32BIS_14400  = 10,  /* ITU-T V.32bis (14400 bps Trellis QAM) */
    MODEM_MOD_V34_28800     = 12,  /* ITU-T V.34 (28800 bps) */
    MODEM_MOD_V34_33600     = 13,  /* ITU-T V.34 (33600 bps) */
    MODEM_MOD_V90_56000     = 14   /* ITU-T V.90 (56000 bps) */
} modem_modulation_t;

/* Top-Level Modem Operating State */
typedef enum {
    MODEM_STATE_COMMAND = 0,       /* On-hook or idle accepting AT commands */
    MODEM_STATE_DIALING,           /* Off-hook playing dialtone / DTMF / pulse & resolving DNS */
    MODEM_STATE_RINGING,           /* Incoming TCP call pulsing RI & emitting RING */
    MODEM_STATE_HANDSHAKING,       /* Playing ITU-T / Bell carrier training sequence */
    MODEM_STATE_ONLINE,            /* Transparent / Telnet data bridge active */
    MODEM_STATE_ONLINE_COMMAND     /* Escaped via +++ or &D1 while call stays up */
} modem_state_t;

/* Active Host DTE Port */
typedef enum {
    MODEM_PORT_AUTO = 0,
    MODEM_PORT_RS232,
    MODEM_PORT_USB
} modem_port_t;

/* Flow Control Mode (AT&K) */
typedef enum {
    MODEM_FLOW_NONE   = 0,         /* AT&K0 */
    MODEM_FLOW_RTSCTS = 3,         /* AT&K3 (Default) */
    MODEM_FLOW_XONXOFF = 4         /* AT&K4 */
} modem_flow_t;

/* Hayes Standard Result Codes */
typedef enum {
    MODEM_RES_OK          = 0,
    MODEM_RES_CONNECT     = 1,
    MODEM_RES_RING        = 2,
    MODEM_RES_NO_CARRIER  = 3,
    MODEM_RES_ERROR       = 4,
    MODEM_RES_CONNECT_1200 = 5,
    MODEM_RES_NO_DIALTONE = 6,
    MODEM_RES_BUSY        = 7,
    MODEM_RES_NO_ANSWER   = 8,
    MODEM_RES_NONE        = 255
} modem_result_t;

/* Persisted Modem Profile (Stored in NVS for Profile 0 and Profile 1) */
typedef struct {
    bool            echo_enabled;       /* ATE0 / ATE1 (default: true) */
    bool            quiet_mode;         /* ATQ0 / ATQ1 (default: false) */
    bool            verbose_mode;       /* ATV0 / ATV1 (default: true) */
    uint8_t         extend_result_x;    /* ATX0..ATX4  (default: 4) */
    uint8_t         speaker_volume;     /* ATL0..ATL3  (default: 2) */
    uint8_t         speaker_mode;       /* ATM0..ATM3  (default: 1) */
    uint8_t         dcd_mode;           /* AT&C0..&C1  (default: 1) */
    uint8_t         dtr_mode;           /* AT&D0..&D3  (default: 2) */
    uint8_t         dsr_mode;           /* AT&S0..&S1  (default: 0) */
    modem_flow_t    flow_control;       /* AT&K0/3/4   (default: RTS/CTS) */
    bool            telnet_mode;        /* AT$NET=0|1  (default: true) */
    bool            eu_call_progress;   /* false=North America (350+440Hz), true=EU (425Hz) */
    bool            auto_baud;          /* AT$ABAUD=0|1 (default: false) */
    bool            pnp_enabled;        /* AT$PNP=0|1   (default: true) */
    bool            tls_enabled;        /* AT$TLS=0|1   (default: false) */
    bool            tls_verify;         /* AT$TLSVFY=0|1 (default: false) */
    modem_port_t    port_mode;          /* AT$PORT=AUTO|RS232|USB (default: AUTO) */
    uint16_t        listen_port;        /* AT$LISTEN    (default: 23) */
    uint32_t        dte_baud;           /* RS-232 UART baud rate (default: 115200) */
    uint8_t         sregs[MODEM_SREG_COUNT];
} modem_profile_t;

/* Core 0 -> Core 1 Audio Synthesizer Command Queue Messages */
typedef enum {
    AUDIO_CMD_STOP = 0,
    AUDIO_CMD_OFF_HOOK_CLICK,
    AUDIO_CMD_DIAL_TONE,
    AUDIO_CMD_DIAL_DTMF,
    AUDIO_CMD_DIAL_PULSE,
    AUDIO_CMD_RINGBACK,
    AUDIO_CMD_BUSY,
    AUDIO_CMD_REORDER,
    AUDIO_CMD_HANDSHAKE,
    AUDIO_CMD_CARRIER_DATA_FSK,
    AUDIO_CMD_SET_VOLUME
} audio_cmd_type_t;

typedef struct {
    audio_cmd_type_t    type;
    modem_modulation_t  modulation;
    bool                answer_mode;    /* false = Originate (ATD), true = Answer (ATA) */
    bool                eu_profile;
    uint8_t             volume;         /* ATL0..3 */
    uint8_t             speaker_mode;   /* ATM0..3 */
    uint8_t             dtmf_ms;        /* S11 timing */
    char                digits[32];     /* Dialed digits or hashed hostname digits */
} audio_cmd_t;

#ifdef __cplusplus
}
#endif

#endif /* MODEM_TYPES_H */
