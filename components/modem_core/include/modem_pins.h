#ifndef MODEM_PINS_H
#define MODEM_PINS_H

/*
 * ESP32-S3-WROOM-1 (N8R2 & N8R8 Compatible) Hardware Pin Assignment
 *
 * Pin Safety Notes:
 * - Strapping pins avoided: GPIO0, GPIO3, GPIO45, GPIO46
 * - SPI Flash & Octal PSRAM (N8R8) avoided: GPIO26..GPIO37
 * - Native USB OTG reserved: GPIO19 (D-), GPIO20 (D+)
 * - Debug Console UART0 left intact: GPIO43 (TX0), GPIO44 (RX0)
 */

/* --- Full 8-Wire RS-232 DCE Interface (via MAX3243 or 2x MAX3232) ---
 * Direction nomenclature follows standard DCE (Modem) DB9 perspective:
 *   - TXD (DB9 Pin 3, SD): Input from Host DTE -> ESP32 UART1 RX
 *   - RXD (DB9 Pin 2, RD): Output to Host DTE  <- ESP32 UART1 TX
 *   - RTS (DB9 Pin 7):     Input from Host DTE -> ESP32 UART1 CTS / GPIO
 *   - CTS (DB9 Pin 8, CS): Output to Host DTE  <- ESP32 UART1 RTS / GPIO
 *   - DTR (DB9 Pin 4, TR): Input from Host DTE -> ESP32 GPIO (Edge Interrupt)
 *   - DSR (DB9 Pin 6):     Output to Host DTE  <- ESP32 GPIO
 *   - DCD (DB9 Pin 1, CD): Output to Host DTE  <- ESP32 GPIO
 *   - RI  (DB9 Pin 9):     Output to Host DTE  <- ESP32 GPIO
 */
#define MODEM_PIN_RS232_TXD_IN      18  /* Host TXD (DB9-3) -> Modem UART RX */
#define MODEM_PIN_RS232_RXD_OUT     17  /*Host RXD (DB9-2) <- Modem UART TX */
#define MODEM_PIN_RS232_RTS_IN      16  /* Host RTS (DB9-7) -> Modem Input   */
#define MODEM_PIN_RS232_CTS_OUT     15  /* Host CTS (DB9-8) <- Modem Output  */
#define MODEM_PIN_RS232_DTR_IN       4  /* Host DTR (DB9-4) -> Modem Input   */
#define MODEM_PIN_RS232_DSR_OUT      5  /* Host DSR (DB9-6) <- Modem Output  */
#define MODEM_PIN_RS232_DCD_OUT      6  /* Host DCD (DB9-1) <- Modem Output  */
#define MODEM_PIN_RS232_RI_OUT       7  /* Host RI  (DB9-9) <- Modem Output  */

/* --- Native USB OTG (CDC-ACM Modern Host Port) --- */
#define MODEM_PIN_USB_DM            19
#define MODEM_PIN_USB_DP            20

/* --- I2S Digital Audio Output (MAX98357A Class-D Amplifier) --- */
#define MODEM_PIN_I2S_BCLK          10
#define MODEM_PIN_I2S_WS            11
#define MODEM_PIN_I2S_DOUT          12

/* --- I2C Status Display (128x64 SSD1306 / SH1106 Monochrome OLED) & DIP Expander --- */
#define MODEM_PIN_I2C_SDA            8
#define MODEM_PIN_I2C_SCL            9
#define MODEM_OLED_I2C_ADDR       0x3C
#define MODEM_DIP_PCF8574_ADDR    0x20

/* USRobotics Courier 8-Switch DIP Switch Bitmask Definitions (bit=1: ON, bit=0: OFF) */
#define MODEM_DIP_SW1_DTR_NORMAL    (1u << 0) /* ON: AT&D2, OFF: AT&D0 */
#define MODEM_DIP_SW2_VERBOSE       (1u << 1) /* ON: ATV1,  OFF: ATV0  */
#define MODEM_DIP_SW3_ENABLE_RES    (1u << 2) /* ON: ATQ0,  OFF: ATQ1  */
#define MODEM_DIP_SW4_ECHO          (1u << 3) /* ON: ATE1,  OFF: ATE0  */
#define MODEM_DIP_SW5_AUTO_ANSWER   (1u << 4) /* ON: ATS0=1,OFF: ATS0=0*/
#define MODEM_DIP_SW6_DCD_NORMAL    (1u << 5) /* ON: AT&C1, OFF: AT&C0 */
#define MODEM_DIP_SW7_TELNET_MODE   (1u << 6) /* ON: $NET=1,OFF: $NET=0*/
#define MODEM_DIP_SW8_PROFILE_SPEED (1u << 7) /* ON: Profile speed, OFF: Force 2400 V.22bis */

/* --- Front-Panel LEDs (8 software-driven + 1 hardwired 3.3V PWR LED) ---
 * Supports either direct GPIO driving or a 74HC595 shift register.
 * Direct GPIO pins allocated on safe upper/lower bank pins:
 */
#define MODEM_PIN_LED_WIFI           1
#define MODEM_PIN_LED_AA             2
#define MODEM_PIN_LED_OH            13
#define MODEM_PIN_LED_SD            14
#define MODEM_PIN_LED_RD            21
#define MODEM_PIN_LED_TR            38
#define MODEM_PIN_LED_CS            39
#define MODEM_PIN_LED_CD            40

/* Optional 74HC595 Shift Register Mode (if jumpers configured for 3-wire LED bus) */
#define MODEM_PIN_SR595_DATA        41
#define MODEM_PIN_SR595_CLK         42
#define MODEM_PIN_SR595_LATCH       47

/* Front-panel LED bitmask definitions (matches physical front panel left-to-right) */
#define MODEM_LED_BIT_WIFI      (1u << 0)
#define MODEM_LED_BIT_AA        (1u << 1)
#define MODEM_LED_BIT_OH        (1u << 2)
#define MODEM_LED_BIT_SD        (1u << 3)
#define MODEM_LED_BIT_RD        (1u << 4)
#define MODEM_LED_BIT_TR        (1u << 5)
#define MODEM_LED_BIT_CS        (1u << 6)
#define MODEM_LED_BIT_CD        (1u << 7)

/* Pulse stretcher minimum duration for SD/RD activity LEDs */
#define MODEM_LED_PULSE_MS          15

#endif /* MODEM_PINS_H */
