/**
 * @file ds18b20_1wire.c
 * @brief Implementacao do protocolo 1-Wire Master e leitura do DS18B20 com CRC-8.
 */

#include "ds18b20_1wire.h"
#include "app_config.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "DS18B20_1W";

/* Comandos ROM e Function do Datasheet DS18B20 */
#define ONEWIRE_CMD_SKIP_ROM        0xCC
#define DS18B20_CMD_CONVERT_T       0x44
#define DS18B20_CMD_READ_SCRATCH    0xBE
#define DS18B20_CONVERSION_MS       760

static portMUX_TYPE s_onewire_mux = portMUX_INITIALIZER_UNLOCKED;

/**
 * @brief Emite pulso de Reset (480 us LOW) e detecta o Presence Pulse do escravo.
 */
static bool onewire_reset(void)
{
    gpio_set_level(APP_PIN_ONEWIRE_DQ, 0);
    esp_rom_delay_us(480);

    portENTER_CRITICAL(&s_onewire_mux);
    gpio_set_level(APP_PIN_ONEWIRE_DQ, 1); /* Libera linha Open-Drain para o pull-up de 4.7k */
    esp_rom_delay_us(70);
    const int presence_low = (gpio_get_level(APP_PIN_ONEWIRE_DQ) == 0);
    portEXIT_CRITICAL(&s_onewire_mux);

    esp_rom_delay_us(410);
    return presence_low;
}

static void onewire_write_bit(uint8_t bit)
{
    if (bit & 0x01) {
        portENTER_CRITICAL(&s_onewire_mux);
        gpio_set_level(APP_PIN_ONEWIRE_DQ, 0);
        esp_rom_delay_us(6);
        gpio_set_level(APP_PIN_ONEWIRE_DQ, 1);
        portEXIT_CRITICAL(&s_onewire_mux);
        esp_rom_delay_us(64);
    } else {
        portENTER_CRITICAL(&s_onewire_mux);
        gpio_set_level(APP_PIN_ONEWIRE_DQ, 0);
        esp_rom_delay_us(60);
        gpio_set_level(APP_PIN_ONEWIRE_DQ, 1);
        portEXIT_CRITICAL(&s_onewire_mux);
        esp_rom_delay_us(10);
    }
}

static uint8_t onewire_read_bit(void)
{
    uint8_t bit = 0;
    portENTER_CRITICAL(&s_onewire_mux);
    gpio_set_level(APP_PIN_ONEWIRE_DQ, 0);
    esp_rom_delay_us(3);
    gpio_set_level(APP_PIN_ONEWIRE_DQ, 1);
    esp_rom_delay_us(10); /* Amostragem dentro da janela obrigatoria de 15 us do datasheet */
    bit = (uint8_t)gpio_get_level(APP_PIN_ONEWIRE_DQ);
    portEXIT_CRITICAL(&s_onewire_mux);

    esp_rom_delay_us(53);
    return bit;
}

static void onewire_write_byte(uint8_t data)
{
    for (int i = 0; i < 8; ++i) {
        onewire_write_bit((data >> i) & 0x01);
    }
}

static uint8_t onewire_read_byte(void)
{
    uint8_t value = 0;
    for (int i = 0; i < 8; ++i) {
        if (onewire_read_bit()) {
            value |= (uint8_t)(1U << i);
        }
    }
    return value;
}

/**
 * @brief Calcula o CRC-8 Dallas/Maxim (polinomio x^8 + x^5 + x^4 + 1 -> 0x8C refletido).
 */
static uint8_t onewire_crc8(const uint8_t *data, size_t len)
{
    uint8_t crc = 0;
    for (size_t i = 0; i < len; ++i) {
        uint8_t inbyte = data[i];
        for (int bit = 0; bit < 8; ++bit) {
            const uint8_t mix = (crc ^ inbyte) & 0x01;
            crc >>= 1;
            if (mix) {
                crc ^= 0x8C;
            }
            inbyte >>= 1;
        }
    }
    return crc;
}

esp_err_t ds18b20_init(void)
{
    /* Modo INPUT_OUTPUT_OD (Open-Drain) evita chavear registrador de direcao a cada bit
     * e elimina risco de curto-circuito quando o sensor puxa DQ para GND. */
    gpio_set_level(APP_PIN_ONEWIRE_DQ, 1);
    const gpio_config_t ow_conf = {
        .pin_bit_mask = (1ULL << APP_PIN_ONEWIRE_DQ),
        .mode = GPIO_MODE_INPUT_OUTPUT_OD,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&ow_conf));

    if (!onewire_reset()) {
        ESP_LOGW(TAG, "Nenhum dispositivo 1-Wire respondeu ao Presence Pulse no GPIO%d", APP_PIN_ONEWIRE_DQ);
        return ESP_ERR_NOT_FOUND;
    }

    ESP_LOGI(TAG, "Sensor DS18B20 detectado no barramento 1-Wire (GPIO%d)", APP_PIN_ONEWIRE_DQ);
    return ESP_OK;
}

esp_err_t ds18b20_read_temperature(float *out_temp_c)
{
    if (out_temp_c == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if (!onewire_reset()) {
        return ESP_ERR_NOT_FOUND;
    }

    onewire_write_byte(ONEWIRE_CMD_SKIP_ROM);
    onewire_write_byte(DS18B20_CMD_CONVERT_T);

    /* Libera a CPU para outras tasks FreeRTOS enquanto o conversor interno de 12 bits atua */
    vTaskDelay(pdMS_TO_TICKS(DS18B20_CONVERSION_MS));

    if (!onewire_reset()) {
        return ESP_ERR_NOT_FOUND;
    }

    onewire_write_byte(ONEWIRE_CMD_SKIP_ROM);
    onewire_write_byte(DS18B20_CMD_READ_SCRATCH);

    uint8_t scratchpad[9] = {0};
    for (int i = 0; i < 9; ++i) {
        scratchpad[i] = onewire_read_byte();
    }

    const uint8_t expected_crc = onewire_crc8(scratchpad, 8);
    if (expected_crc != scratchpad[8]) {
        ESP_LOGW(TAG, "Erro de integridade CRC-8 no Scratchpad (calc=0x%02X, lido=0x%02X)",
                 expected_crc, scratchpad[8]);
        return ESP_ERR_INVALID_CRC;
    }

    const int16_t raw_temp = (int16_t)(((uint16_t)scratchpad[1] << 8) | scratchpad[0]);
    *out_temp_c = (float)raw_temp / 16.0f;
    return ESP_OK;
}
