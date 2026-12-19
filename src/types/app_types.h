/**
 * @file app_types.h
 * @brief Estruturas de dados compartilhadas, maquina de estados e eventos FreeRTOS.
 */

#ifndef APP_TYPES_H
#define APP_TYPES_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Codigos de falha de protecao do modulo.
 */
typedef enum {
    FAULT_NONE = 0,
    FAULT_OVERCURRENT,      /**< Corrente excedeu o limite configurado */
    FAULT_OVERTEMPERATURE,  /**< Temperatura do borne excedeu limite termico */
    FAULT_SENSOR_ERROR      /**< Falha persistente de comunicacao 1-Wire / CRC */
} ecoswitch_fault_t;

/**
 * @brief Tipos de eventos processados pela Control Task via fila FreeRTOS.
 */
typedef enum {
    APP_EVENT_NONE = 0,
    APP_EVENT_BUTTON_SHORT_PRESS,   /**< Alterna rele (ou rearma falha se condicao normalizada) */
    APP_EVENT_BUTTON_LONG_PRESS,    /**< Alterna Modo Eco Standby (sustentabilidade) */
    APP_EVENT_MQTT_SET_RELAY,       /**< Comando remoto ON/OFF */
    APP_EVENT_MQTT_TOGGLE_RELAY,    /**< Comando remoto TOGGLE */
    APP_EVENT_MQTT_RESET_FAULT,     /**< Comando remoto para limpar falha travada (latch) */
    APP_EVENT_MQTT_SET_ECO,         /**< Ativa/desativa corte automatico de standby */
    APP_EVENT_MQTT_SET_MAX_CURR,    /**< Ajusta limite de sobrecorrente remotamente */
    APP_EVENT_PROTECTION_TRIP       /**< Disparo imediato vindo da task de sensores */
} ecoswitch_event_type_t;

/**
 * @brief Mensagem trafegada na fila principal de eventos (QueueHandle_t).
 */
typedef struct {
    ecoswitch_event_type_t type;
    union {
        bool bool_val;
        float float_val;
        ecoswitch_fault_t fault_code;
    } payload;
} ecoswitch_event_t;

/**
 * @brief Estado global do sistema protegido por Mutex.
 */
typedef struct {
    /* Estado de atuacao e seguranca */
    bool relay_on;
    bool eco_mode_enabled;
    ecoswitch_fault_t active_fault;

    /* Grandezas medidas e integradas */
    float current_rms_a;
    float sensor_preview_a;     /**< Corrente lida no ADC mesmo com rele desligado (util p/ simulacao) */
    float voltage_rms_v;
    float active_power_w;
    double energy_total_wh;
    float temperature_c;
    bool temp_sensor_ok;

    /* Limites configuraveis e contadores */
    float max_current_limit_a;
    float max_temp_limit_c;
    uint32_t standby_seconds;
    uint32_t eco_cutoffs_count;
    uint32_t uptime_seconds;

    /* Conectividade */
    bool wifi_connected;
    bool mqtt_connected;
} ecoswitch_state_t;

#endif /* APP_TYPES_H */
