/**
 * @file app_config.h
 * @brief Mapeamento de hardware (baseado no Datasheet ESP32) e parametros de operacao.
 *
 * Justificativas de Engenharia (ESP32 Datasheet & Technical Reference Manual):
 * - GPIO 34 (ADC1_CH6): Escolhido propositalmente no bloco ADC1 porque o bloco ADC2
 *   compartilha arbitragem de hardware com o radio Wi-Fi (falhando quando o Wi-Fi esta ativo).
 *   Pinos GPIO 34-39 sao Input-Only e nao possuem pull-up interno, ideais para sinais analogicos.
 * - GPIO 27: Possui suporte a pull-up interno e interrupcao de borda (usado no interruptor fisico).
 * - GPIO 21 / GPIO 22: Pinos padrao para barramento I2C Fast-Mode (400 kHz) sem conflito com strapping pins.
 * - GPIO 4: Pino bidirecional configurado em Open-Drain (coletor aberto) para barramento 1-Wire (DS18B20).
 * - GPIO 25, 26, 33: Saidas digitais livres de boot-strapping (diferente de GPIO 0, 2, 12, 15).
 */

#ifndef APP_CONFIG_H
#define APP_CONFIG_H

#include "driver/gpio.h"
#include "hal/adc_types.h"

/* ======================== PINAGEM DE HARDWARE ======================== */
#define APP_PIN_I2C_SDA             GPIO_NUM_21
#define APP_PIN_I2C_SCL             GPIO_NUM_22
#define APP_I2C_PORT                0
#define APP_I2C_FREQ_HZ             400000
#define APP_OLED_I2C_ADDR           0x3C

#define APP_PIN_ONEWIRE_DQ          GPIO_NUM_4

#define APP_PIN_BUTTON              GPIO_NUM_27
#define APP_BUTTON_DEBOUNCE_US      (45 * 1000)      /* 45 ms via esp_timer */
#define APP_BUTTON_LONG_PRESS_US    (1200 * 1000)    /* 1.2 s alterna Modo Eco / limpa falha */

#define APP_PIN_RELAY               GPIO_NUM_26
#define APP_PIN_LED_ECO             GPIO_NUM_33
#define APP_PIN_LED_FAULT           GPIO_NUM_25

/* GPIO 34 corresponde ao ADC1 Canal 6 no ESP32 classico */
#define APP_ADC_UNIT                ADC_UNIT_1
#define APP_ADC_CHANNEL             ADC_CHANNEL_6
#define APP_ADC_SAMPLES             16               /* Multisampling para reducao de ruido */
#define APP_ADC_EMA_ALPHA           0.35f            /* Filtro exponencial (EMA) */

/* ======================== PARAMETROS ELETRICOS & SEGURANCA ======================== */
#define APP_MAINS_VOLTAGE_V         127.0f           /* Tensao nominal da rede (127V Brasil) */
#define APP_SENSOR_MAX_CURRENT_A    20.0f            /* Fundo de escala do transdutor (3.3V = 20A) */
#define APP_DEFAULT_OVERCURRENT_A   16.0f            /* Desarme por sobrecorrente (NBR 14136: 10A/20A) */
#define APP_DEFAULT_OVERTEMP_C      65.0f            /* Desarme termico no borne (fuga/mau contato) */
#define APP_THERMAL_HYSTERESIS_C    5.0f             /* Histerese para rearmar apos resfriamento */

/* ======================== SUSTENTABILIDADE (ECO STANDBY) ======================== */
#define APP_ECO_STANDBY_MIN_W       1.0f             /* Potencia minima caracterizando carga em standby */
#define APP_ECO_STANDBY_MAX_W       15.0f            /* Limite superior de consumo fantasma (vampire power) */
#define APP_ECO_STANDBY_TIMEOUT_S   30               /* Tempo em standby ate corte automatico (30s p/ demo) */

/* ======================== CONECTIVIDADE WI-FI & MQTT ======================== */
/* Wokwi fornece o AP aberto "Wokwi-GUEST" com acesso real a internet na simulacao */
#define APP_WIFI_SSID               "Wokwi-GUEST"
#define APP_WIFI_PASSWORD           ""
#define APP_WIFI_RECONNECT_MS       5000

#define APP_MQTT_BROKER_URI         "mqtt://broker.hivemq.com:1883"
#define APP_MQTT_TOPIC_TELEMETRY    "smartly_demo/ecoswitch/telemetry"
#define APP_MQTT_TOPIC_STATUS       "smartly_demo/ecoswitch/status"
#define APP_MQTT_TOPIC_CMD          "smartly_demo/ecoswitch/cmd"

/* ======================== PERIODOS DAS TASKS FREERTOS ======================== */
#define APP_SENSOR_PERIOD_MS        500
#define APP_CONTROL_TICK_MS         250
#define APP_DISPLAY_PERIOD_MS       500
#define APP_TELEMETRY_PERIOD_MS     5000
#define APP_NVS_SAVE_INTERVAL_S     30

#endif /* APP_CONFIG_H */
