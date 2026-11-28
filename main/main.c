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
#include "driver/i2s_std.h"
#include "esp_timer.h"
#include "esp_wifi.h"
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

typedef struct {
    modem_session_t     session;
    QueueHandle_t       audio_cmd_q;
    volatile bool       audio_seq_done;
} esp32_modem_hw_t;

static esp32_modem_hw_t g_hw;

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
}

/* --- Session HAL Callbacks --- */

static void hal_serial_tx(void *ctx, const uint8_t *data, size_t len)
{
    (void)ctx;
    uart_write_bytes(RS232_UART_NUM, (const char *)data, len);
}

static void hal_audio_cmd(void *ctx, const audio_cmd_t *cmd)
{
    esp32_modem_hw_t *hw = (esp32_modem_hw_t *)ctx;
    hw->audio_seq_done = false;
    xQueueSend(hw->audio_cmd_q, cmd, 0);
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

static bool hal_wifi_connect(void *ctx, const char *ssid, const char *password)
{
    (void)ctx;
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
    ESP_ERROR_CHECK(i2s_channel_enable(tx_chan));

    ESP_LOGI(TAG, "Core 1: 24 kHz ITU-T DSP Synthesizer started");

    while (1) {
        audio_cmd_t cmd;
        while (xQueueReceive(hw->audio_cmd_q, &cmd, 0) == pdTRUE) {
            modem_dsp_apply_command(&dsp, &cmd);
        }
        modem_dsp_render(&dsp, pcm_buf, I2S_DMA_BLOCK_SAMPLES);
        hw->audio_seq_done = modem_dsp_is_sequence_done(&dsp);

        size_t bytes_written = 0;
        i2s_channel_write(tx_chan, pcm_buf, sizeof(pcm_buf), &bytes_written, portMAX_DELAY);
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

    modem_session_hal_t hal = {
        .serial_tx      = hal_serial_tx,
        .audio_cmd      = hal_audio_cmd,
        .save_profile   = hal_save_profile,
        .load_profile   = hal_load_profile,
        .save_phonebook = hal_save_phonebook,
        .wifi_connect   = hal_wifi_connect
    };
    modem_session_init(&g_hw.session, &hal, &g_hw);
    hal_load_profile(&g_hw, 0, &g_hw.session.at.active);

    hw_gpio_init();
    hw_uart_init(g_hw.session.at.active.dte_baud);

    xTaskCreatePinnedToCore(dsp_audio_task, "dsp_audio", 6144, &g_hw, 18, NULL, 1);
    xTaskCreatePinnedToCore(protocol_io_task, "proto_io", 8192, &g_hw, 10, NULL, 0);
}
