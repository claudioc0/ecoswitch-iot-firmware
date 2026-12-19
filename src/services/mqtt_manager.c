/**
 * @file mqtt_manager.c
 * @brief Implementacao orientada a eventos (esp_event) do Wi-Fi STA e ESP-MQTT com Last Will (LWT).
 */

#include "mqtt_manager.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app_config.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "mqtt_client.h"

static const char *TAG = "MQTT_MGR";

static QueueHandle_t s_cmd_queue = NULL;
static esp_mqtt_client_handle_t s_mqtt_client = NULL;
static esp_timer_handle_t s_wifi_retry_timer = NULL;
static volatile bool s_wifi_connected = false;
static volatile bool s_mqtt_connected = false;
static bool s_mqtt_started = false;

static const char *fault_to_json_str(ecoswitch_fault_t fault)
{
    switch (fault) {
        case FAULT_OVERCURRENT:     return "OVERCURRENT";
        case FAULT_OVERTEMPERATURE: return "OVERTEMPERATURE";
        case FAULT_SENSOR_ERROR:    return "SENSOR_ERROR";
        default:                    return "NONE";
    }
}

static void wifi_retry_timer_cb(void *arg)
{
    (void)arg;
    if (!s_wifi_connected) {
        ESP_LOGI(TAG, "Tentando reconexao Wi-Fi ao SSID '%s'...", APP_WIFI_SSID);
        esp_wifi_connect();
    }
}

/**
 * @brief Parser leve e seguro para comandos remotos em texto simples ou JSON.
 * Exemplos aceitos:
 *   ON | OFF | TOGGLE | RESET
 *   {"relay":"ON"} | {"relay":"OFF"} | {"relay":"TOGGLE"}
 *   {"reset_fault":true} | {"eco_mode":true} | {"eco_mode":false} | {"max_current":12.5}
 */
static void parse_and_dispatch_command(const char *data, int data_len)
{
    if (data == NULL || data_len <= 0 || s_cmd_queue == NULL) {
        return;
    }

    char buf[128];
    const size_t copy_len = ((size_t)data_len < (sizeof(buf) - 1)) ? (size_t)data_len : (sizeof(buf) - 1);
    memcpy(buf, data, copy_len);
    buf[copy_len] = '\0';

    ESP_LOGI(TAG, "Comando MQTT recebido: %s", buf);

    ecoswitch_event_t evt = {0};

    if (strcmp(buf, "ON") == 0 || strstr(buf, "\"relay\":\"ON\"") != NULL || strstr(buf, "\"relay\": \"ON\"") != NULL) {
        evt.type = APP_EVENT_MQTT_SET_RELAY;
        evt.payload.bool_val = true;
        xQueueSend(s_cmd_queue, &evt, 0);
    } else if (strcmp(buf, "OFF") == 0 || strstr(buf, "\"relay\":\"OFF\"") != NULL || strstr(buf, "\"relay\": \"OFF\"") != NULL) {
        evt.type = APP_EVENT_MQTT_SET_RELAY;
        evt.payload.bool_val = false;
        xQueueSend(s_cmd_queue, &evt, 0);
    } else if (strcmp(buf, "TOGGLE") == 0 || strstr(buf, "\"relay\":\"TOGGLE\"") != NULL || strstr(buf, "\"relay\": \"TOGGLE\"") != NULL) {
        evt.type = APP_EVENT_MQTT_TOGGLE_RELAY;
        xQueueSend(s_cmd_queue, &evt, 0);
    }

    if (strcmp(buf, "RESET") == 0 || strstr(buf, "\"reset_fault\":true") != NULL || strstr(buf, "\"reset_fault\": true") != NULL) {
        evt.type = APP_EVENT_MQTT_RESET_FAULT;
        xQueueSend(s_cmd_queue, &evt, 0);
    }

    if (strstr(buf, "\"eco_mode\":true") != NULL || strstr(buf, "\"eco_mode\": true") != NULL) {
        evt.type = APP_EVENT_MQTT_SET_ECO;
        evt.payload.bool_val = true;
        xQueueSend(s_cmd_queue, &evt, 0);
    } else if (strstr(buf, "\"eco_mode\":false") != NULL || strstr(buf, "\"eco_mode\": false") != NULL) {
        evt.type = APP_EVENT_MQTT_SET_ECO;
        evt.payload.bool_val = false;
        xQueueSend(s_cmd_queue, &evt, 0);
    }

    const char *max_curr_key = strstr(buf, "\"max_current\"");
    if (max_curr_key != NULL) {
        const char *colon = strchr(max_curr_key, ':');
        if (colon != NULL) {
            const float limit_a = strtof(colon + 1, NULL);
            if (limit_a >= 1.0f && limit_a <= APP_SENSOR_MAX_CURRENT_A) {
                evt.type = APP_EVENT_MQTT_SET_MAX_CURR;
                evt.payload.float_val = limit_a;
                xQueueSend(s_cmd_queue, &evt, 0);
            }
        }
    }
}

static void mqtt_event_handler(void *handler_args, esp_event_base_t base, int32_t event_id, void *event_data)
{
    (void)handler_args;
    (void)base;
    esp_mqtt_event_handle_t event = (esp_mqtt_event_handle_t)event_data;

    switch ((esp_mqtt_event_id_t)event_id) {
        case MQTT_EVENT_CONNECTED:
            s_mqtt_connected = true;
            ESP_LOGI(TAG, "Conectado ao Broker MQTT (%s)", APP_MQTT_BROKER_URI);
            esp_mqtt_client_publish(s_mqtt_client, APP_MQTT_TOPIC_STATUS, "{\"status\":\"online\"}", 0, 1, 1);
            esp_mqtt_client_subscribe(s_mqtt_client, APP_MQTT_TOPIC_CMD, 1);
            break;

        case MQTT_EVENT_DISCONNECTED:
            s_mqtt_connected = false;
            ESP_LOGW(TAG, "Desconectado do Broker MQTT");
            break;

        case MQTT_EVENT_DATA:
            if (event->topic != NULL &&
                (size_t)event->topic_len == strlen(APP_MQTT_TOPIC_CMD) &&
                strncmp(event->topic, APP_MQTT_TOPIC_CMD, (size_t)event->topic_len) == 0) {
                parse_and_dispatch_command(event->data, event->data_len);
            }
            break;

        case MQTT_EVENT_ERROR:
            ESP_LOGW(TAG, "Evento de erro reportado pelo transporte MQTT");
            break;

        default:
            break;
    }
}

static void start_mqtt_client_once(void)
{
    if (s_mqtt_started) {
        return;
    }

    const esp_mqtt_client_config_t mqtt_cfg = {
        .broker = {
            .address.uri = APP_MQTT_BROKER_URI,
        },
        .session = {
            .last_will = {
                .topic = APP_MQTT_TOPIC_STATUS,
                .msg = "{\"status\":\"offline\"}",
                .msg_len = 0,
                .qos = 1,
                .retain = true,
            },
        },
    };

    s_mqtt_client = esp_mqtt_client_init(&mqtt_cfg);
    if (s_mqtt_client != NULL) {
        esp_mqtt_client_register_event(s_mqtt_client, ESP_EVENT_ANY_ID, mqtt_event_handler, NULL);
        esp_mqtt_client_start(s_mqtt_client);
        s_mqtt_started = true;
    }
}

static void wifi_ip_event_handler(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data)
{
    (void)arg;
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        s_wifi_connected = false;
        s_mqtt_connected = false;
        ESP_LOGW(TAG, "Wi-Fi desconectado (operando em modo Local/Offline-First). Nova tentativa em %d ms",
                 APP_WIFI_RECONNECT_MS);
        esp_timer_stop(s_wifi_retry_timer);
        esp_timer_start_once(s_wifi_retry_timer, (uint64_t)APP_WIFI_RECONNECT_MS * 1000ULL);
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
        s_wifi_connected = true;
        ESP_LOGI(TAG, "Wi-Fi conectado! IP obtido: " IPSTR, IP2STR(&event->ip_info.ip));
        start_mqtt_client_once();
    }
}

esp_err_t mqtt_manager_init(QueueHandle_t event_queue)
{
    s_cmd_queue = event_queue;

    const esp_timer_create_args_t retry_args = {
        .callback = &wifi_retry_timer_cb,
        .arg = NULL,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "wifi_retry"
    };
    ESP_ERROR_CHECK(esp_timer_create(&retry_args, &s_wifi_retry_timer));

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_ip_event_handler, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_ip_event_handler, NULL, NULL));

    wifi_config_t wifi_config = {0};
    strncpy((char *)wifi_config.sta.ssid, APP_WIFI_SSID, sizeof(wifi_config.sta.ssid) - 1);
    strncpy((char *)wifi_config.sta.password, APP_WIFI_PASSWORD, sizeof(wifi_config.sta.password) - 1);
    wifi_config.sta.threshold.authmode = (strlen(APP_WIFI_PASSWORD) == 0) ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA2_PSK;

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));
    ESP_ERROR_CHECK(esp_wifi_start());

    ESP_LOGI(TAG, "Servico Wi-Fi STA iniciado (SSID='%s', topico cmd='%s')",
             APP_WIFI_SSID, APP_MQTT_TOPIC_CMD);
    return ESP_OK;
}

bool mqtt_manager_is_wifi_connected(void)
{
    return s_wifi_connected;
}

bool mqtt_manager_is_mqtt_connected(void)
{
    return s_mqtt_connected;
}

esp_err_t mqtt_manager_publish_telemetry(const ecoswitch_state_t *state)
{
    if (state == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!s_mqtt_connected || s_mqtt_client == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    char payload[320];
    snprintf(payload, sizeof(payload),
             "{"
             "\"relay\":\"%s\","
             "\"eco_mode\":%s,"
             "\"fault\":\"%s\","
             "\"voltage_v\":%.1f,"
             "\"current_a\":%.2f,"
             "\"power_w\":%.1f,"
             "\"energy_wh\":%.3f,"
             "\"temp_c\":%.2f,"
             "\"max_current_a\":%.1f,"
             "\"eco_cutoffs\":%lu,"
             "\"uptime_s\":%lu"
             "}",
             state->relay_on ? "ON" : "OFF",
             state->eco_mode_enabled ? "true" : "false",
             fault_to_json_str(state->active_fault),
             state->voltage_rms_v,
             state->current_rms_a,
             state->active_power_w,
             state->energy_total_wh,
             state->temperature_c,
             state->max_current_limit_a,
             (unsigned long)state->eco_cutoffs_count,
             (unsigned long)state->uptime_seconds);

    const int msg_id = esp_mqtt_client_publish(
        s_mqtt_client, APP_MQTT_TOPIC_TELEMETRY, payload, 0, 0, 0);
    return (msg_id >= 0) ? ESP_OK : ESP_FAIL;
}
