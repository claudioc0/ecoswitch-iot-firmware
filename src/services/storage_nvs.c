/**
 * @file storage_nvs.c
 * @brief Implementacao do servico de armazenamento nao-volatil (NVS).
 */

#include "storage_nvs.h"
#include "app_config.h"
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "STORAGE_NVS";
static const char *NVS_NAMESPACE = "ecoswitch";

esp_err_t storage_nvs_init(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "Particao NVS requer limpeza (%s). Reformatando...", esp_err_to_name(err));
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    return err;
}

void storage_nvs_load(double *out_energy_wh, bool *out_eco_enabled, float *out_max_current_a)
{
    if (out_energy_wh) {
        *out_energy_wh = 0.0;
    }
    if (out_eco_enabled) {
        *out_eco_enabled = true;
    }
    if (out_max_current_a) {
        *out_max_current_a = APP_DEFAULT_OVERCURRENT_A;
    }

    nvs_handle_t handle;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &handle) != ESP_OK) {
        ESP_LOGI(TAG, "Primeiro boot detectado: aplicando parametros padrao de fabrica");
        return;
    }

    uint64_t energy_mwh = 0;
    if (out_energy_wh && nvs_get_u64(handle, "energy_mwh", &energy_mwh) == ESP_OK) {
        *out_energy_wh = (double)energy_mwh / 1000.0;
    }

    uint8_t eco_u8 = 1;
    if (out_eco_enabled && nvs_get_u8(handle, "eco_en", &eco_u8) == ESP_OK) {
        *out_eco_enabled = (eco_u8 != 0);
    }

    uint32_t max_curr_ma = 0;
    if (out_max_current_a && nvs_get_u32(handle, "max_curr_ma", &max_curr_ma) == ESP_OK) {
        if (max_curr_ma >= 1000 && max_curr_ma <= 20000) {
            *out_max_current_a = (float)max_curr_ma / 1000.0f;
        }
    }

    nvs_close(handle);
    ESP_LOGI(TAG, "Estado restaurado da NVS: Energia=%.3f Wh, Eco=%d, Imax=%.1f A",
             out_energy_wh ? *out_energy_wh : 0.0,
             out_eco_enabled ? *out_eco_enabled : 1,
             out_max_current_a ? *out_max_current_a : APP_DEFAULT_OVERCURRENT_A);
}

esp_err_t storage_nvs_save(double energy_wh, bool eco_enabled, float max_current_a)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        return err;
    }

    const uint64_t energy_mwh = (energy_wh > 0.0) ? (uint64_t)(energy_wh * 1000.0) : 0ULL;
    const uint8_t eco_u8 = eco_enabled ? 1U : 0U;
    const uint32_t max_curr_ma = (uint32_t)(max_current_a * 1000.0f);

    nvs_set_u64(handle, "energy_mwh", energy_mwh);
    nvs_set_u8(handle, "eco_en", eco_u8);
    nvs_set_u32(handle, "max_curr_ma", max_curr_ma);

    err = nvs_commit(handle);
    nvs_close(handle);
    return err;
}
