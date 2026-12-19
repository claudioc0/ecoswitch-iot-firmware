/**
 * @file button_isr.c
 * @brief Interrupcao externa de GPIO com debounce assincrono via FreeRTOS Timer (xTimerResetFromISR)
 *        e medicao de clique curto/longo com esp_timer_get_time().
 */

#include "button_isr.h"
#include "app_config.h"
#include "app_types.h"
#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/timers.h"

static const char *TAG = "BUTTON_ISR";

static QueueHandle_t s_event_queue = NULL;
static TimerHandle_t s_debounce_timer = NULL;
static int64_t s_press_timestamp_us = 0;
static bool s_stable_pressed = false;

/**
 * @brief Callback executado no contexto seguro da Timer Service Task apos estabilizacao do contato mecanico.
 */
static void debounce_timer_callback(TimerHandle_t xTimer)
{
    (void)xTimer;
    /* Botao em configuracao Active-Low (pressionado = nivel 0) */
    const bool currently_pressed = (gpio_get_level(APP_PIN_BUTTON) == 0);

    if (currently_pressed && !s_stable_pressed) {
        s_stable_pressed = true;
        s_press_timestamp_us = esp_timer_get_time();
    } else if (!currently_pressed && s_stable_pressed) {
        s_stable_pressed = false;
        const int64_t held_us = esp_timer_get_time() - s_press_timestamp_us;

        ecoswitch_event_t evt = {0};
        if (held_us >= APP_BUTTON_LONG_PRESS_US) {
            evt.type = APP_EVENT_BUTTON_LONG_PRESS;
        } else {
            evt.type = APP_EVENT_BUTTON_SHORT_PRESS;
        }

        if (s_event_queue != NULL) {
            xQueueSend(s_event_queue, &evt, 0);
        }
    }
}

/**
 * @brief Rotina de Servico de Interrupcao (ISR) minimalista e 100% ISR-safe.
 * Apenas reinicia a janela one-shot de debounce via API FromISR e solicita troca de contexto se necessario.
 */
static void IRAM_ATTR gpio_button_isr_handler(void *arg)
{
    (void)arg;
    BaseType_t high_task_awoken = pdFALSE;
    if (s_debounce_timer != NULL) {
        xTimerResetFromISR(s_debounce_timer, &high_task_awoken);
    }
    if (high_task_awoken == pdTRUE) {
        portYIELD_FROM_ISR();
    }
}

esp_err_t button_isr_init(QueueHandle_t event_queue)
{
    if (event_queue == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    s_event_queue = event_queue;

    const TickType_t debounce_ticks = pdMS_TO_TICKS(APP_BUTTON_DEBOUNCE_US / 1000);
    s_debounce_timer = xTimerCreate(
        "btn_debounce",
        (debounce_ticks > 0) ? debounce_ticks : 1,
        pdFALSE, /* One-shot (auto-reload desabilitado) */
        NULL,
        debounce_timer_callback
    );
    if (s_debounce_timer == NULL) {
        return ESP_ERR_NO_MEM;
    }

    const gpio_config_t btn_conf = {
        .pin_bit_mask = (1ULL << APP_PIN_BUTTON),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_ANYEDGE,
    };
    ESP_ERROR_CHECK(gpio_config(&btn_conf));

    /* Flag 0 (padrao) garante que a ISR seja suspensa automaticamente durante escritas na SPI Flash/NVS */
    esp_err_t err = gpio_install_isr_service(0);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }

    ESP_ERROR_CHECK(gpio_isr_handler_add(APP_PIN_BUTTON, gpio_button_isr_handler, NULL));
    ESP_LOGI(TAG, "Interruptor fisico configurado no GPIO%d (Debounce=%dms via xTimerResetFromISR, LongPress=%dms)",
             APP_PIN_BUTTON, APP_BUTTON_DEBOUNCE_US / 1000, APP_BUTTON_LONG_PRESS_US / 1000);
    return ESP_OK;
}
