/**
 * @file relay_gpio.c
 * @brief Implementacao do acionamento do rele e LEDs de status.
 */

#include "relay_gpio.h"
#include "app_config.h"
#include "driver/gpio.h"
#include "esp_log.h"

static const char *TAG = "RELAY_GPIO";

esp_err_t relay_gpio_init(void)
{
    /* Pre-carrega nivel logico BAIXO nos registradores de saida antes de habilitar o buffer,
     * evitando pulso espúrio (chattering) no rele durante o boot do microcontrolador. */
    gpio_set_level(APP_PIN_RELAY, 0);
    gpio_set_level(APP_PIN_LED_ECO, 0);
    gpio_set_level(APP_PIN_LED_FAULT, 0);

    const gpio_config_t out_conf = {
        .pin_bit_mask = (1ULL << APP_PIN_RELAY) |
                        (1ULL << APP_PIN_LED_ECO) |
                        (1ULL << APP_PIN_LED_FAULT),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };

    esp_err_t err = gpio_config(&out_conf);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "Saidas inicializadas em estado seguro (Rele=GPIO%d, EcoLED=GPIO%d, FaultLED=GPIO%d)",
                 APP_PIN_RELAY, APP_PIN_LED_ECO, APP_PIN_LED_FAULT);
    }
    return err;
}

void relay_gpio_set_state(bool turn_on)
{
    gpio_set_level(APP_PIN_RELAY, turn_on ? 1 : 0);
}

void relay_gpio_update_leds(bool relay_on, bool fault_active)
{
    gpio_set_level(APP_PIN_LED_ECO, (relay_on && !fault_active) ? 1 : 0);
    gpio_set_level(APP_PIN_LED_FAULT, fault_active ? 1 : 0);
}
