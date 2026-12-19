/**
 * @file main.c
 * @brief EcoSwitch IoT - Arquitetura Multitarefa FreeRTOS para Automacao Residencial Sustentavel.
 *
 * Arquitetura de Tasks e Sincronizacao:
 * - control_task   (Prio 6): Maquina de estados deterministica orientada a fila (QueueHandle_t).
 *                            Gerencia o rele, intertravamentos de seguranca, corte Eco Standby e NVS.
 * - sensor_task    (Prio 5): Aquisicao periodica do ADC1 (corrente/potencia/integracao Wh) e
 *                            barramento 1-Wire (temperatura DS18B20 com CRC-8). Dispara trip prioritario.
 * - telemetry_task (Prio 4): Publicacao periodica JSON via MQTT e diagnostico estruturado via UART.
 * - display_task   (Prio 3): Atualizacao da interface local OLED SSD1306 via I2C (400 kHz) usando
 *                            padrao Snapshot (retencao do Mutex < 5 us para evitar inversao de prioridade).
 */

#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_timer.h"

#include "app_config.h"
#include "app_types.h"
#include "button_isr.h"
#include "ds18b20_1wire.h"
#include "mqtt_manager.h"
#include "power_adc.h"
#include "relay_gpio.h"
#include "ssd1306_i2c.h"
#include "storage_nvs.h"

static const char *TAG = "ECOSWITCH_MAIN";

static SemaphoreHandle_t s_state_mutex = NULL;
static QueueHandle_t s_event_queue = NULL;
static ecoswitch_state_t s_state;
static bool s_oled_available = false;

/**
 * @brief Copia um snapshot consistente do estado global mantendo o mutex bloqueado pelo menor tempo possivel.
 */
static void get_state_snapshot(ecoswitch_state_t *out_snapshot)
{
    xSemaphoreTake(s_state_mutex, portMAX_DELAY);
    *out_snapshot = s_state;
    xSemaphoreGive(s_state_mutex);
}

/**
 * @brief Aplica mudanca fisica no rele e LEDs respeitando bloqueios de seguranca (Interlock).
 * @note Deve ser chamada com s_state_mutex adquirido.
 */
static void apply_relay_output_locked(bool desired_on)
{
    if (desired_on && s_state.active_fault != FAULT_NONE) {
        ESP_LOGW(TAG, "Acionamento bloqueado: falha de protecao ativa (codigo=%d)", s_state.active_fault);
        desired_on = false;
    }

    s_state.relay_on = desired_on;
    if (!desired_on) {
        s_state.current_rms_a = 0.0f;
        s_state.active_power_w = 0.0f;
        s_state.standby_seconds = 0;
    }

    relay_gpio_set_state(s_state.relay_on);
    relay_gpio_update_leds(s_state.relay_on, s_state.active_fault != FAULT_NONE);
}

/**
 * @brief Verifica se a condicao fisica que gerou a falha ja retornou a faixa segura (histerese).
 * @note Deve ser chamada com s_state_mutex adquirido.
 */
static bool try_clear_fault_locked(void)
{
    if (s_state.active_fault == FAULT_NONE) {
        return true;
    }

    if (s_state.active_fault == FAULT_OVERTEMPERATURE) {
        const float safe_temp = s_state.max_temp_limit_c - APP_THERMAL_HYSTERESIS_C;
        if (s_state.temp_sensor_ok && s_state.temperature_c > safe_temp) {
            ESP_LOGW(TAG, "Rearme negado: borne ainda aquecido (%.1f C > %.1f C)",
                     s_state.temperature_c, safe_temp);
            return false;
        }
    }

    ESP_LOGI(TAG, "Falha de protecao rearmada com sucesso!");
    s_state.active_fault = FAULT_NONE;
    relay_gpio_update_leds(s_state.relay_on, false);
    return true;
}

/**
 * @brief Task de Aquisicao de Sensores e Integracao de Energia (Prioridade 5).
 */
static void sensor_task(void *arg)
{
    (void)arg;
    int64_t last_sample_us = esp_timer_get_time();
    uint32_t cycle_count = 0;

    while (1) {
        float measured_a = 0.0f;
        const esp_err_t adc_err = power_adc_read_current(&measured_a);

        float measured_temp_c = 0.0f;
        bool update_temp = false;
        esp_err_t temp_err = ESP_OK;

        /* Leitura 1-Wire a cada 2 ciclos para equilibrar responsividade do ADC1 e tempo de conversao */
        if ((cycle_count % 2) == 0) {
            update_temp = true;
            temp_err = ds18b20_read_temperature(&measured_temp_c);
        }
        cycle_count++;

        const int64_t now_us = esp_timer_get_time();
        const double dt_hours = (double)(now_us - last_sample_us) / (3600.0 * 1000000.0);
        last_sample_us = now_us;

        ecoswitch_fault_t trip_reason = FAULT_NONE;

        xSemaphoreTake(s_state_mutex, portMAX_DELAY);

        if (adc_err == ESP_OK) {
            s_state.sensor_preview_a = measured_a;
            if (s_state.relay_on) {
                s_state.current_rms_a = measured_a;
                s_state.active_power_w = s_state.voltage_rms_v * measured_a;
                s_state.energy_total_wh += (double)s_state.active_power_w * dt_hours;

                if (s_state.current_rms_a > s_state.max_current_limit_a) {
                    trip_reason = FAULT_OVERCURRENT;
                }
            } else {
                s_state.current_rms_a = 0.0f;
                s_state.active_power_w = 0.0f;
            }
        }

        if (update_temp) {
            if (temp_err == ESP_OK) {
                s_state.temperature_c = measured_temp_c;
                s_state.temp_sensor_ok = true;
                if (measured_temp_c > s_state.max_temp_limit_c && trip_reason == FAULT_NONE) {
                    trip_reason = FAULT_OVERTEMPERATURE;
                }
            } else {
                s_state.temp_sensor_ok = false;
            }
        }

        s_state.wifi_connected = mqtt_manager_is_wifi_connected();
        s_state.mqtt_connected = mqtt_manager_is_mqtt_connected();
        s_state.uptime_seconds = (uint32_t)(now_us / 1000000LL);

        xSemaphoreGive(s_state_mutex);

        /* Envia evento de protecao no inicio da fila (prioridade maxima) para desarme imediato */
        if (trip_reason != FAULT_NONE) {
            ecoswitch_event_t trip_evt = {
                .type = APP_EVENT_PROTECTION_TRIP,
                .payload.fault_code = trip_reason,
            };
            xQueueSendToFront(s_event_queue, &trip_evt, 0);
        }

        vTaskDelay(pdMS_TO_TICKS(APP_SENSOR_PERIOD_MS));
    }
}

/**
 * @brief Task Principal de Controle, Seguranca e Automacao Sustentavel (Prioridade 6).
 */
static void control_task(void *arg)
{
    (void)arg;
    int64_t last_second_tick_us = esp_timer_get_time();
    uint32_t seconds_since_nvs_save = 0;
    double last_saved_energy_wh = 0.0;
    bool config_dirty = false;

    while (1) {
        ecoswitch_event_t evt;
        if (xQueueReceive(s_event_queue, &evt, pdMS_TO_TICKS(APP_CONTROL_TICK_MS)) == pdTRUE) {
            xSemaphoreTake(s_state_mutex, portMAX_DELAY);

            switch (evt.type) {
                case APP_EVENT_PROTECTION_TRIP:
                    if (s_state.active_fault != evt.payload.fault_code) {
                        s_state.active_fault = evt.payload.fault_code;
                        apply_relay_output_locked(false);
                        ESP_LOGE(TAG, "DESARME DE PROTECAO! Codigo=%d (I=%.2fA, T=%.1fC)",
                                 evt.payload.fault_code, s_state.sensor_preview_a, s_state.temperature_c);
                    }
                    break;

                case APP_EVENT_BUTTON_SHORT_PRESS:
                    if (s_state.active_fault != FAULT_NONE) {
                        try_clear_fault_locked();
                    } else {
                        apply_relay_output_locked(!s_state.relay_on);
                        ESP_LOGI(TAG, "Botao fisico (clique curto): Rele -> %s",
                                 s_state.relay_on ? "ON" : "OFF");
                    }
                    break;

                case APP_EVENT_BUTTON_LONG_PRESS:
                    if (s_state.active_fault != FAULT_NONE) {
                        try_clear_fault_locked();
                    } else {
                        s_state.eco_mode_enabled = !s_state.eco_mode_enabled;
                        s_state.standby_seconds = 0;
                        config_dirty = true;
                        ESP_LOGI(TAG, "Botao fisico (clique longo): Modo Eco Standby -> %s",
                                 s_state.eco_mode_enabled ? "ATIVADO" : "DESATIVADO");
                    }
                    break;

                case APP_EVENT_MQTT_SET_RELAY:
                    apply_relay_output_locked(evt.payload.bool_val);
                    ESP_LOGI(TAG, "Comando MQTT: Rele -> %s", s_state.relay_on ? "ON" : "OFF");
                    break;

                case APP_EVENT_MQTT_TOGGLE_RELAY:
                    apply_relay_output_locked(!s_state.relay_on);
                    ESP_LOGI(TAG, "Comando MQTT (TOGGLE): Rele -> %s", s_state.relay_on ? "ON" : "OFF");
                    break;

                case APP_EVENT_MQTT_RESET_FAULT:
                    try_clear_fault_locked();
                    break;

                case APP_EVENT_MQTT_SET_ECO:
                    s_state.eco_mode_enabled = evt.payload.bool_val;
                    s_state.standby_seconds = 0;
                    config_dirty = true;
                    ESP_LOGI(TAG, "Comando MQTT: Modo Eco Standby -> %s",
                             s_state.eco_mode_enabled ? "ATIVADO" : "DESATIVADO");
                    break;

                case APP_EVENT_MQTT_SET_MAX_CURR:
                    s_state.max_current_limit_a = evt.payload.float_val;
                    config_dirty = true;
                    ESP_LOGI(TAG, "Comando MQTT: Novo limite de sobrecorrente = %.1f A",
                             s_state.max_current_limit_a);
                    break;

                default:
                    break;
            }

            xSemaphoreGive(s_state_mutex);
        }

        /* Avaliacao periodica de 1 Hz (Corte Sustentavel de Standby + Persistencia NVS) */
        const int64_t now_us = esp_timer_get_time();
        if ((now_us - last_second_tick_us) >= 1000000LL) {
            last_second_tick_us = now_us;
            seconds_since_nvs_save++;

            bool do_nvs_save = false;
            double save_wh = 0.0;
            bool save_eco = true;
            float save_imax = APP_DEFAULT_OVERCURRENT_A;

            xSemaphoreTake(s_state_mutex, portMAX_DELAY);

            if (s_state.relay_on && s_state.eco_mode_enabled) {
                const bool in_standby_band =
                    (s_state.active_power_w >= APP_ECO_STANDBY_MIN_W) &&
                    (s_state.active_power_w <= APP_ECO_STANDBY_MAX_W);

                if (in_standby_band) {
                    s_state.standby_seconds++;
                    if (s_state.standby_seconds >= APP_ECO_STANDBY_TIMEOUT_S) {
                        apply_relay_output_locked(false);
                        s_state.eco_cutoffs_count++;
                        ESP_LOGI(TAG, "ECO STANDBY AUTO-OFF: Carga ociosa cortada automaticamente para economia de energia!");
                    }
                } else {
                    s_state.standby_seconds = 0;
                }
            } else {
                s_state.standby_seconds = 0;
            }

            if (config_dirty ||
                (seconds_since_nvs_save >= APP_NVS_SAVE_INTERVAL_S &&
                 (s_state.energy_total_wh - last_saved_energy_wh) >= 0.01)) {
                do_nvs_save = true;
                save_wh = s_state.energy_total_wh;
                save_eco = s_state.eco_mode_enabled;
                save_imax = s_state.max_current_limit_a;
                last_saved_energy_wh = save_wh;
                config_dirty = false;
                seconds_since_nvs_save = 0;
            }

            xSemaphoreGive(s_state_mutex);

            /* Escrita em Flash NVS realizada FORA da secao critica do Mutex */
            if (do_nvs_save) {
                storage_nvs_save(save_wh, save_eco, save_imax);
            }
        }
    }
}

/**
 * @brief Task de Interface Local OLED I2C (Prioridade 3).
 */
static void display_task(void *arg)
{
    (void)arg;
    ecoswitch_state_t snapshot;

    while (1) {
        if (s_oled_available) {
            get_state_snapshot(&snapshot);
            ssd1306_render_dashboard(&snapshot);
        }
        vTaskDelay(pdMS_TO_TICKS(APP_DISPLAY_PERIOD_MS));
    }
}

/**
 * @brief Task de Telemetria MQTT e Log Serial Estruturado (Prioridade 4).
 */
static void telemetry_task(void *arg)
{
    (void)arg;
    ecoswitch_state_t snapshot;

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(APP_TELEMETRY_PERIOD_MS));
        get_state_snapshot(&snapshot);

        ESP_LOGI(TAG, "[TELEMETRIA] Rele=%s | Eco=%s | I=%.2fA (PotSim=%.2fA) | P=%.1fW | E=%.3fWh | T=%.1fC | Falha=%d | MQTT=%s",
                 snapshot.relay_on ? "ON" : "OFF",
                 snapshot.eco_mode_enabled ? "ON" : "OFF",
                 snapshot.current_rms_a,
                 snapshot.sensor_preview_a,
                 snapshot.active_power_w,
                 snapshot.energy_total_wh,
                 snapshot.temperature_c,
                 snapshot.active_fault,
                 snapshot.mqtt_connected ? "ONLINE" : "OFFLINE");

        if (snapshot.mqtt_connected) {
            mqtt_manager_publish_telemetry(&snapshot);
        }
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "==========================================================");
    ESP_LOGI(TAG, " EcoSwitch IoT v1.0 - Automacao Residencial Sustentavel");
    ESP_LOGI(TAG, " ESP-IDF + FreeRTOS | ADC1 + 1-Wire + I2C + GPIO ISR + MQTT");
    ESP_LOGI(TAG, "==========================================================");

    /* 1. Inicializa saidas de potencia imediatamente em estado seguro */
    ESP_ERROR_CHECK(relay_gpio_init());

    /* 2. Inicializa armazenamento NVS e restaura metricas */
    ESP_ERROR_CHECK(storage_nvs_init());

    memset(&s_state, 0, sizeof(s_state));
    s_state.voltage_rms_v = APP_MAINS_VOLTAGE_V;
    s_state.max_temp_limit_c = APP_DEFAULT_OVERTEMP_C;
    storage_nvs_load(&s_state.energy_total_wh, &s_state.eco_mode_enabled, &s_state.max_current_limit_a);

    /* 3. Cria primitivas de sincronizacao do FreeRTOS */
    s_state_mutex = xSemaphoreCreateMutex();
    s_event_queue = xQueueCreate(16, sizeof(ecoswitch_event_t));
    configASSERT(s_state_mutex != NULL && s_event_queue != NULL);

    /* 4. Inicializa barramentos e sensores locais */
    ESP_ERROR_CHECK(power_adc_init());
    ESP_ERROR_CHECK(button_isr_init(s_event_queue));

    if (ds18b20_init() == ESP_OK) {
        s_state.temp_sensor_ok = true;
    }

    if (ssd1306_init() == ESP_OK) {
        s_oled_available = true;
    }

    /* 5. Inicia conectividade Wi-Fi STA + MQTT (nao-bloqueante / offline-first) */
    ESP_ERROR_CHECK(mqtt_manager_init(s_event_queue));

    /* 6. Instancia tasks FreeRTOS com prioridades escalonadas por criticidade temporal */
    xTaskCreatePinnedToCore(control_task,   "ctrl_task",   4096, NULL, 6, NULL, 1);
    xTaskCreatePinnedToCore(sensor_task,    "sensor_task", 4096, NULL, 5, NULL, 1);
    xTaskCreatePinnedToCore(telemetry_task, "telem_task",  4096, NULL, 4, NULL, 0);
    xTaskCreatePinnedToCore(display_task,   "disp_task",   4096, NULL, 3, NULL, 1);

    ESP_LOGI(TAG, "Sistema operacional em execucao. Pressione o botao azul (GPIO%d) ou envie comando MQTT!",
             APP_PIN_BUTTON);
}
