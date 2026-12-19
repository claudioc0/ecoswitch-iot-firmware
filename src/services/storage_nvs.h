/**
 * @file storage_nvs.h
 * @brief Persistencia em memoria flash NVS (Non-Volatile Storage) para energia acumulada e parametros.
 */

#ifndef STORAGE_NVS_H
#define STORAGE_NVS_H

#include <stdbool.h>
#include "esp_err.h"

/**
 * @brief Inicializa a particao NVS tratando eventual necessidade de reformatacao.
 */
esp_err_t storage_nvs_init(void);

/**
 * @brief Carrega dados persistidos (usa valores default caso seja o primeiro boot).
 */
void storage_nvs_load(double *out_energy_wh, bool *out_eco_enabled, float *out_max_current_a);

/**
 * @brief Persiste a energia acumulada e configuracoes atuais na flash NVS.
 */
esp_err_t storage_nvs_save(double energy_wh, bool eco_enabled, float max_current_a);

#endif /* STORAGE_NVS_H */
