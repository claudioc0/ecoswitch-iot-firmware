/**
 * @file mqtt_manager.h
 * @brief Gerenciador assincrono de conectividade Wi-Fi Station e telemetria/comandos MQTT.
 */

#ifndef MQTT_MANAGER_H
#define MQTT_MANAGER_H

#include <stdbool.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "app_types.h"

/**
 * @brief Inicializa a pilha TCP/IP, Wi-Fi STA (modo offline-first com reconexao automatica) e cliente MQTT.
 *
 * @param event_queue Fila FreeRTOS para encaminhar comandos recebidos da nuvem.
 */
esp_err_t mqtt_manager_init(QueueHandle_t event_queue);

/**
 * @brief Consulta status atual da conexao Wi-Fi (IP obtido).
 */
bool mqtt_manager_is_wifi_connected(void);

/**
 * @brief Consulta status atual da sessao com o broker MQTT.
 */
bool mqtt_manager_is_mqtt_connected(void);

/**
 * @brief Publica pacote JSON de telemetria no topico configurado.
 */
esp_err_t mqtt_manager_publish_telemetry(const ecoswitch_state_t *state);

#endif /* MQTT_MANAGER_H */
