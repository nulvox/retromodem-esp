/*
 * ESP32-S3 Retro Modem — Thin Hardware Bootstrap & Dual-Core FreeRTOS Adapter
 *
 * Core 0: Polls ESP32-S3 UART1 & GPIO pins (DTR/RTS) and drives DCE outputs
 *         (CTS/DCD/DSR/RI) + 8 Front-Panel LEDs via `modem_session_t`.
 * Core 1: 24 kHz 16-bit I2S DMA Real-Time ITU-T / Bell DSP Audio Synthesizer.
 */

#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "driver/uart.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/i2s_std.h"
#include "soc/i2s_struct.h"
#include "soc/soc.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "esp_event.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "nvs.h"

#include "modem_pins.h"
#include "modem_types.h"
#include "modem_dsp.h"
#include "modem_session.h"

static const char *TAG = "retromodem";

#define RS232_UART_NUM          UART_NUM_1
#define I2S_DMA_BLOCK_SAMPLES   256

/*
 * Detect Espressif's QEMU emulator (`-machine esp32s3`):
 *   1. Check `DR_REG_SYSCON_BASE + 0x3F8` (`0x600263F8`) for the 32-bit ASCII
 *      signature "QEMU" (`0x51454D55`).
 *   2. Also check `I2S0.date.date == 0` (on physical ESP32-S3 silicon, the I2S0
 *      hardware version register resets to `0x2009070`; in QEMU v9.0.0, `apbctrl_mem`
 *      at `0x6002607c` masks `esp32s3.iomem` across the `0x60026000` page and I2S0
 *      MMIO is unmapped, reading 0).
 */
#define ESP32S3_SYSCON_ORIGIN_REG   0x600263F8UL
#define ESP32S3_QEMU_ORIGIN_MAGIC   0x51454D55UL

static inline bool is_running_in_qemu(void)
{
    return (REG_READ(ESP32S3_SYSCON_ORIGIN_REG) == ESP32S3_QEMU_ORIGIN_MAGIC) ||
           (I2S0.date.date == 0);
}

typedef struct {
    bool    is_rx;
    uint8_t byte;
} fsk_byte_msg_t;

typedef struct {
    modem_session_t         session;
    QueueHandle_t           audio_cmd_q;
    QueueHandle_t           fsk_byte_q;
    volatile bool           audio_seq_done;
    bool                    wifi_ready;
    uint32_t                wifi_backoff_sec;
    uint64_t                wifi_retry_at_us;
    i2c_master_bus_handle_t i2c_bus;
    i2c_master_dev_handle_t dip_dev;
    bool                    dip_present;
    volatile uint64_t       autobaud_fall_us;
    volatile uint32_t       autobaud_pulse_us;
} esp32_modem_hw_t;

static esp32_modem_hw_t g_hw;

static void IRAM_ATTR rxd_autobaud_isr_handler(void *arg)
{
    esp32_modem_hw_t *hw = (esp32_modem_hw_t *)arg;
    uint64_t now = (uint64_t)esp_timer_get_time();
    int level = gpio_get_level(MODEM_PIN_RS232_TXD_IN);
    if (level == 0) {
        hw->autobaud_fall_us = now;
    } else if (hw->autobaud_fall_us != 0) {
        uint64_t width = now - hw->autobaud_fall_us;
        hw->autobaud_fall_us = 0;
        if (width >= 3 && width <= 4000 && hw->autobaud_pulse_us == 0) {
            hw->autobaud_pulse_us = (uint32_t)width;
        }
    }
}

static void hw_gpio_init(void)
{
    const uint64_t out_mask =
        (1ULL << MODEM_PIN_RS232_CTS_OUT) |
        (1ULL << MODEM_PIN_RS232_DSR_OUT) |
        (1ULL << MODEM_PIN_RS232_DCD_OUT) |
        (1ULL << MODEM_PIN_RS232_RI_OUT)  |
        (1ULL << MODEM_PIN_LED_WIFI)      |
        (1ULL << MODEM_PIN_LED_AA)        |
        (1ULL << MODEM_PIN_LED_OH)        |
        (1ULL << MODEM_PIN_LED_SD)        |
        (1ULL << MODEM_PIN_LED_RD)        |
        (1ULL << MODEM_PIN_LED_TR)        |
        (1ULL << MODEM_PIN_LED_CS)        |
        (1ULL << MODEM_PIN_LED_CD);

    gpio_config_t out_cfg = {
        .pin_bit_mask = out_mask,
        .mode         = GPIO_MODE_OUTPUT,
        .pull_up_en   = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE
    };
    gpio_config(&out_cfg);

    const uint64_t in_mask =
        (1ULL << MODEM_PIN_RS232_DTR_IN) |
        (1ULL << MODEM_PIN_RS232_RTS_IN);

    gpio_config_t in_cfg = {
        .pin_bit_mask = in_mask,
        .mode         = GPIO_MODE_INPUT,
        .pull_up_en   = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE
    };
    gpio_config(&in_cfg);
}

static void hw_apply_lines(const modem_hw_lines_t *lines)
{
    /* MAX3243/MAX3232 TTL inputs are active LOW for RS-232 +V asserted */
    gpio_set_level(MODEM_PIN_RS232_CTS_OUT, lines->cts_out ? 0 : 1);
    gpio_set_level(MODEM_PIN_RS232_DCD_OUT, lines->dcd_out ? 0 : 1);
    gpio_set_level(MODEM_PIN_RS232_DSR_OUT, lines->dsr_out ? 0 : 1);
    gpio_set_level(MODEM_PIN_RS232_RI_OUT,  lines->ri_out  ? 0 : 1);

    /* Front-Panel LEDs are active HIGH */
    gpio_set_level(MODEM_PIN_LED_WIFI, (lines->led_mask & MODEM_LED_BIT_WIFI) ? 1 : 0);
    gpio_set_level(MODEM_PIN_LED_AA,   (lines->led_mask & MODEM_LED_BIT_AA)   ? 1 : 0);
    gpio_set_level(MODEM_PIN_LED_OH,   (lines->led_mask & MODEM_LED_BIT_OH)   ? 1 : 0);
    gpio_set_level(MODEM_PIN_LED_SD,   (lines->led_mask & MODEM_LED_BIT_SD)   ? 1 : 0);
    gpio_set_level(MODEM_PIN_LED_RD,   (lines->led_mask & MODEM_LED_BIT_RD)   ? 1 : 0);
    gpio_set_level(MODEM_PIN_LED_TR,   (lines->led_mask & MODEM_LED_BIT_TR)   ? 1 : 0);
    gpio_set_level(MODEM_PIN_LED_CS,   (lines->led_mask & MODEM_LED_BIT_CS)   ? 1 : 0);
    gpio_set_level(MODEM_PIN_LED_CD,   (lines->led_mask & MODEM_LED_BIT_CD)   ? 1 : 0);
}

static void hw_uart_init(uint32_t baud_rate)
{
    uart_config_t uart_cfg = {
        .baud_rate  = (int)baud_rate,
        .data_bits  = UART_DATA_8_BITS,
        .parity     = UART_PARITY_DISABLE,
        .stop_bits  = UART_STOP_BITS_1,
        .flow_ctrl  = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT
    };
    uart_driver_install(RS232_UART_NUM, 4096, 4096, 0, NULL, 0);
    uart_param_config(RS232_UART_NUM, &uart_cfg);
    uart_set_pin(RS232_UART_NUM,
                 MODEM_PIN_RS232_RXD_OUT,
                 MODEM_PIN_RS232_TXD_IN,
                 UART_PIN_NO_CHANGE,
                 UART_PIN_NO_CHANGE);

    /* Attach start-bit pulse-width edge ISR on MODEM_PIN_RS232_TXD_IN (GPIO18) for AT$ABAUD=1 */
    esp_err_t isr_err = gpio_install_isr_service(0);
    if (isr_err == ESP_OK || isr_err == ESP_ERR_INVALID_STATE) {
        (void)gpio_set_intr_type(MODEM_PIN_RS232_TXD_IN, GPIO_INTR_ANYEDGE);
        (void)gpio_isr_handler_add(MODEM_PIN_RS232_TXD_IN, rxd_autobaud_isr_handler, &g_hw);
    }
}

/* --- Session HAL Callbacks --- */

static void hal_serial_tx(void *ctx, const uint8_t *data, size_t len)
{
    (void)ctx;
    uart_write_bytes(RS232_UART_NUM, (const char *)data, len);
}

static void hal_set_dte_baud(void *ctx, uint32_t new_baud)
{
    (void)ctx;
    if (!modem_is_valid_dte_baud(new_baud)) {
        return;
    }
    (void)uart_wait_tx_done(RS232_UART_NUM, pdMS_TO_TICKS(100));
    (void)uart_set_baudrate(RS232_UART_NUM, new_baud);
}

static void hw_i2c_dip_init(esp32_modem_hw_t *hw)
{
    i2c_master_bus_config_t bus_cfg = {
        .i2c_port          = I2C_NUM_0,
        .sda_io_num        = MODEM_PIN_I2C_SDA,
        .scl_io_num        = MODEM_PIN_I2C_SCL,
        .clk_source        = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    if (i2c_new_master_bus(&bus_cfg, &hw->i2c_bus) != ESP_OK) {
        return;
    }
    if (i2c_master_probe(hw->i2c_bus, MODEM_DIP_PCF8574_ADDR, 25) == ESP_OK) {
        i2c_device_config_t dev_cfg = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address  = MODEM_DIP_PCF8574_ADDR,
            .scl_speed_hz    = 100000,
        };
        if (i2c_master_bus_add_device(hw->i2c_bus, &dev_cfg, &hw->dip_dev) == ESP_OK) {
            hw->dip_present = true;
            ESP_LOGI(TAG, "PCF8574 8-position DIP switch bank detected at I2C 0x%02X",
                     MODEM_DIP_PCF8574_ADDR);
        }
    }
}

static bool hal_read_dip_switches(void *ctx, uint8_t *sw_mask_out)
{
    esp32_modem_hw_t *hw = (esp32_modem_hw_t *)ctx;
    if (!hw || !hw->dip_present || !hw->dip_dev || !sw_mask_out) {
        return false;
    }
    uint8_t raw = 0xFF;
    if (i2c_master_receive(hw->dip_dev, &raw, 1, 25) != ESP_OK) {
        return false;
    }
    /* PCF8574 switches pull inputs to GND when closed (ON); invert so bit=1 means ON */
    *sw_mask_out = (uint8_t)(~raw);
    return true;
}

static void hal_audio_cmd(void *ctx, const audio_cmd_t *cmd)
{
    esp32_modem_hw_t *hw = (esp32_modem_hw_t *)ctx;
    hw->audio_seq_done = false;
    xQueueSend(hw->audio_cmd_q, cmd, 0);
}

static void hal_fsk_push_byte(void *ctx, bool is_rx, uint8_t byte)
{
    esp32_modem_hw_t *hw = (esp32_modem_hw_t *)ctx;
    if (!hw || !hw->fsk_byte_q) {
        return;
    }
    fsk_byte_msg_t msg = {
        .is_rx = is_rx,
        .byte  = byte
    };
    xQueueSend(hw->fsk_byte_q, &msg, 0);
}

static bool hal_save_profile(void *ctx, uint8_t idx, const modem_profile_t *prof)
{
    (void)ctx;
    nvs_handle_t h;
    if (nvs_open("modem", NVS_READWRITE, &h) != ESP_OK) return false;
    char key[16];
    snprintf(key, sizeof(key), "prof_%u", (unsigned)idx);
    esp_err_t err = nvs_set_blob(h, key, prof, sizeof(*prof));
    if (err == ESP_OK) nvs_commit(h);
    nvs_close(h);
    return (err == ESP_OK);
}

static bool hal_load_profile(void *ctx, uint8_t idx, modem_profile_t *prof_out)
{
    (void)ctx;
    nvs_handle_t h;
    if (nvs_open("modem", NVS_READONLY, &h) != ESP_OK) return false;
    char key[16];
    snprintf(key, sizeof(key), "prof_%u", (unsigned)idx);
    size_t len = sizeof(*prof_out);
    esp_err_t err = nvs_get_blob(h, key, prof_out, &len);
    nvs_close(h);
    return (err == ESP_OK && len == sizeof(*prof_out));
}

static bool hal_save_phonebook(void *ctx, uint8_t slot, const char *entry)
{
    (void)ctx;
    nvs_handle_t h;
    if (nvs_open("modem", NVS_READWRITE, &h) != ESP_OK) return false;
    char key[16];
    snprintf(key, sizeof(key), "pb_%u", (unsigned)slot);
    esp_err_t err = nvs_set_str(h, key, entry);
    if (err == ESP_OK) nvs_commit(h);
    nvs_close(h);
    return (err == ESP_OK);
}

static void hal_load_all_phonebook(modem_at_t *at)
{
    nvs_handle_t h;
    if (!at || nvs_open("modem", NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    for (unsigned slot = 0; slot < MODEM_PHONEBOOK_SLOTS; slot++) {
        char key[16];
        snprintf(key, sizeof(key), "pb_%u", slot);
        size_t len = sizeof(at->phonebook[slot]);
        if (nvs_get_str(h, key, at->phonebook[slot], &len) != ESP_OK) {
            at->phonebook[slot][0] = '\0';
        }
    }
    nvs_close(h);
}

static void hal_save_wifi_creds(const char *ssid, const char *password)
{
    nvs_handle_t h;
    if (nvs_open("modem", NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    (void)nvs_set_str(h, "wifi_ssid", ssid ? ssid : "");
    (void)nvs_set_str(h, "wifi_pass", password ? password : "");
    (void)nvs_commit(h);
    nvs_close(h);
}

static bool hal_load_wifi_creds(modem_at_t *at)
{
    nvs_handle_t h;
    if (!at || nvs_open("modem", NVS_READONLY, &h) != ESP_OK) {
        return false;
    }
    size_t ssid_len = sizeof(at->wifi_ssid);
    size_t pass_len = sizeof(at->wifi_pass);
    esp_err_t e1 = nvs_get_str(h, "wifi_ssid", at->wifi_ssid, &ssid_len);
    esp_err_t e2 = nvs_get_str(h, "wifi_pass", at->wifi_pass, &pass_len);
    nvs_close(h);
    if (e1 != ESP_OK) {
        at->wifi_ssid[0] = '\0';
    }
    if (e2 != ESP_OK) {
        at->wifi_pass[0] = '\0';
    }
    return (e1 == ESP_OK && at->wifi_ssid[0] != '\0');
}

static void wifi_event_handler(void *arg,
                               esp_event_base_t event_base,
                               int32_t event_id,
                               void *event_data)
{
    esp32_modem_hw_t *hw = (esp32_modem_hw_t *)arg;
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        hw->session.wifi_connected = false;
        hw->session.wifi_ip_str[0] = '\0';
        if (hw->wifi_ready && hw->session.at.wifi_ssid[0] != '\0') {
            uint32_t delay_s = (hw->wifi_backoff_sec == 0) ? 1u : hw->wifi_backoff_sec;
            hw->wifi_retry_at_us = (uint64_t)esp_timer_get_time() + ((uint64_t)delay_s * 1000000ULL);
            hw->wifi_backoff_sec = (delay_s < 16u) ? (delay_s * 2u) : 30u;
        }
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *ev = (const ip_event_got_ip_t *)event_data;
        snprintf(hw->session.wifi_ip_str, sizeof(hw->session.wifi_ip_str),
                 IPSTR, IP2STR(&ev->ip_info.ip));
        hw->session.wifi_connected = true;
        hw->wifi_backoff_sec = 0;
        hw->wifi_retry_at_us = 0;
    }
}

static void hw_wifi_init(esp32_modem_hw_t *hw)
{
    if (esp_netif_init() != ESP_OK) {
        return;
    }
    if (esp_event_loop_create_default() != ESP_OK) {
        return;
    }
    (void)esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    if (esp_wifi_init(&cfg) != ESP_OK) {
        ESP_LOGW(TAG, "Wi-Fi driver init failed; continuing offline");
        return;
    }

    (void)esp_event_handler_instance_register(WIFI_EVENT,
                                              ESP_EVENT_ANY_ID,
                                              &wifi_event_handler,
                                              hw,
                                              NULL);
    (void)esp_event_handler_instance_register(IP_EVENT,
                                              IP_EVENT_STA_GOT_IP,
                                              &wifi_event_handler,
                                              hw,
                                              NULL);
    if (esp_wifi_set_mode(WIFI_MODE_STA) != ESP_OK) {
        return;
    }

    /*
     * Upstream Espressif QEMU (`-machine esp32s3`) does not emulate the 2.4 GHz RF/BB PHY,
     * so `esp_wifi_start()` -> `phy_init` analog RF calibration blocks forever waiting on
     * unemulated radio registers. All digital netif, event loop, and Wi-Fi driver allocations
     * above still execute in QEMU.
     */
    if (is_running_in_qemu()) {
        ESP_LOGW(TAG, "QEMU detected (SYSCON_ORIGIN='QEMU'); skipping esp_wifi_start RF calibration");
        return;
    }
    if (esp_wifi_start() == ESP_OK) {
        hw->wifi_ready = true;
    }
}

static bool hal_wifi_connect(void *ctx, const char *ssid, const char *password)
{
    esp32_modem_hw_t *hw = (esp32_modem_hw_t *)ctx;
    hal_save_wifi_creds(ssid, password);
    if (!hw || !hw->wifi_ready) {
        return true;
    }
    hw->wifi_backoff_sec = 0;
    hw->wifi_retry_at_us = 0;
    wifi_config_t wifi_cfg;
    memset(&wifi_cfg, 0, sizeof(wifi_cfg));
    strncpy((char *)wifi_cfg.sta.ssid, ssid, sizeof(wifi_cfg.sta.ssid) - 1);
    strncpy((char *)wifi_cfg.sta.password, password, sizeof(wifi_cfg.sta.password) - 1);
    esp_wifi_disconnect();
    esp_wifi_set_config(WIFI_IF_STA, &wifi_cfg);
    esp_wifi_connect();
    return true;
}

/* --- Core 1: Real-Time 24 kHz I2S DSP Task --- */

static void dsp_audio_task(void *arg)
{
    esp32_modem_hw_t *hw = (esp32_modem_hw_t *)arg;
    static modem_dsp_t dsp;
    static int16_t pcm_buf[I2S_DMA_BLOCK_SAMPLES];

    modem_dsp_init(&dsp);

    /*
     * Both `i2s_new_channel()` (GDMA channel + DMA descriptor allocation + interrupt matrix)
     * and `i2s_channel_init_std_mode()` (24 kHz clock divider + GPIO matrix routing) execute
     * unconditionally on both real ESP32-S3 silicon and QEMU (`-machine esp32s3`).
     * Under QEMU, the I2S0 peripheral state machine is unemulated, so `i2s_channel_enable()`
     * and `i2s_channel_write()` are replaced by a software frame timer delay.
     */
    const bool in_qemu = is_running_in_qemu();
    i2s_chan_handle_t tx_chan = NULL;

    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan_cfg.dma_desc_num  = 6;
    chan_cfg.dma_frame_num = I2S_DMA_BLOCK_SAMPLES;
    ESP_ERROR_CHECK(i2s_new_channel(&chan_cfg, &tx_chan, NULL));

    i2s_std_config_t std_cfg = {
        .clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG(MODEM_DSP_SAMPLE_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = MODEM_PIN_I2S_BCLK,
            .ws   = MODEM_PIN_I2S_WS,
            .dout = MODEM_PIN_I2S_DOUT,
            .din  = I2S_GPIO_UNUSED,
            .invert_flags = { .mclk_inv = false, .bclk_inv = false, .ws_inv = false }
        }
    };
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(tx_chan, &std_cfg));
    if (!in_qemu) {
        ESP_ERROR_CHECK(i2s_channel_enable(tx_chan));
    }

    ESP_LOGI(TAG, "Core 1: 24 kHz ITU-T DSP Synthesizer started (%s)",
             in_qemu ? "QEMU software timer pacing" : "I2S0 DMA");

    const TickType_t sw_block_ticks =
        pdMS_TO_TICKS((I2S_DMA_BLOCK_SAMPLES * 1000) / MODEM_DSP_SAMPLE_RATE);

    while (1) {
        audio_cmd_t cmd;
        while (xQueueReceive(hw->audio_cmd_q, &cmd, 0) == pdTRUE) {
            modem_dsp_apply_command(&dsp, &cmd);
        }
        fsk_byte_msg_t fsk_msg;
        while (xQueueReceive(hw->fsk_byte_q, &fsk_msg, 0) == pdTRUE) {
            if (fsk_msg.is_rx) {
                modem_dsp_push_fsk_rx_byte(&dsp, fsk_msg.byte);
            } else {
                modem_dsp_push_fsk_tx_byte(&dsp, fsk_msg.byte);
            }
        }
        modem_dsp_render(&dsp, pcm_buf, I2S_DMA_BLOCK_SAMPLES);
        hw->audio_seq_done = modem_dsp_is_sequence_done(&dsp);

        if (!in_qemu) {
            size_t bytes_written = 0;
            i2s_channel_write(tx_chan, pcm_buf, sizeof(pcm_buf), &bytes_written, portMAX_DELAY);
        } else {
            vTaskDelay(sw_block_ticks > 0 ? sw_block_ticks : 1);
        }
    }
}

/* --- Core 0: Session & Hardware Pin Loop --- */

static void protocol_io_task(void *arg)
{
    esp32_modem_hw_t *hw = (esp32_modem_hw_t *)arg;
    uint8_t rx_buf[256];

    ESP_LOGI(TAG, "Core 0: DCE Protocol & Serial Task started");

    while (1) {
        uint64_t now_us = (uint64_t)esp_timer_get_time();
        bool dtr_active = (gpio_get_level(MODEM_PIN_RS232_DTR_IN) == 0);
        bool rts_active = (gpio_get_level(MODEM_PIN_RS232_RTS_IN) == 0);

        /* Check measured start-bit pulse width from GPIO18 ISR when AT$ABAUD=1 is active */
        uint32_t pulse_us = hw->autobaud_pulse_us;
        if (pulse_us != 0) {
            hw->autobaud_pulse_us = 0;
            (void)modem_session_apply_autobaud_pulse(&hw->session, pulse_us);
        }

        /* Check scheduled exponential backoff Wi-Fi STA auto-reconnect timer */
        if (hw->wifi_retry_at_us != 0 && now_us >= hw->wifi_retry_at_us) {
            hw->wifi_retry_at_us = 0;
            if (hw->wifi_ready && !hw->session.wifi_connected &&
                hw->session.at.wifi_ssid[0] != '\0') {
                (void)esp_wifi_connect();
            }
        }

        int nread = uart_read_bytes(RS232_UART_NUM, rx_buf, sizeof(rx_buf), 0);
        if (nread > 0) {
            modem_session_receive_serial(&hw->session, rx_buf, (size_t)nread, now_us);
        }

        modem_session_step(&hw->session, now_us, dtr_active, rts_active, hw->audio_seq_done);
        hw_apply_lines(&hw->session.hw_lines);
        vTaskDelay(pdMS_TO_TICKS(1));
    }
}

void app_main(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ESP_ERROR_CHECK(nvs_flash_init());
    }

    memset(&g_hw, 0, sizeof(g_hw));
    g_hw.audio_cmd_q = xQueueCreate(8, sizeof(audio_cmd_t));
    g_hw.fsk_byte_q  = xQueueCreate(MODEM_DSP_FSK_FIFO_SIZE, sizeof(fsk_byte_msg_t));

    modem_session_hal_t hal = {
        .serial_tx         = hal_serial_tx,
        .audio_cmd         = hal_audio_cmd,
        .fsk_push_byte     = hal_fsk_push_byte,
        .save_profile      = hal_save_profile,
        .load_profile      = hal_load_profile,
        .save_phonebook    = hal_save_phonebook,
        .wifi_connect      = hal_wifi_connect,
        .set_dte_baud      = hal_set_dte_baud,
        .read_dip_switches = hal_read_dip_switches
    };
    modem_session_init(&g_hw.session, &hal, &g_hw);
    if (hal_load_profile(&g_hw, 0, &g_hw.session.at.stored[0])) {
        g_hw.session.at.active = g_hw.session.at.stored[0];
    }
    (void)hal_load_profile(&g_hw, 1, &g_hw.session.at.stored[1]);
    hal_load_all_phonebook(&g_hw.session.at);

    hw_i2c_dip_init(&g_hw);
    uint8_t dip_mask = 0;
    if (hal_read_dip_switches(&g_hw, &dip_mask)) {
        modem_apply_dip_switches(&g_hw.session.at.active, dip_mask);
    }

    hw_wifi_init(&g_hw);
    if (hal_load_wifi_creds(&g_hw.session.at) && g_hw.wifi_ready) {
        (void)hal_wifi_connect(&g_hw, g_hw.session.at.wifi_ssid, g_hw.session.at.wifi_pass);
    }

    hw_gpio_init();
    hw_uart_init(g_hw.session.at.active.dte_baud);

    xTaskCreatePinnedToCore(dsp_audio_task, "dsp_audio", 6144, &g_hw, 18, NULL, 1);
    xTaskCreatePinnedToCore(protocol_io_task, "proto_io", 8192, &g_hw, 10, NULL, 0);
}
