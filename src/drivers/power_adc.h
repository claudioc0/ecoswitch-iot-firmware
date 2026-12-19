/**
 * @file power_adc.h
 * @brief Aquisicao analogica de corrente no ADC1 com calibracao por eFuse e filtragem EMA.
 */

#ifndef POWER_ADC_H
#define POWER_ADC_H

#include "esp_err.h"

/**
 * @brief Inicializa o conversor ADC1 Oneshot e esquema de calibracao de tensao.
 */
esp_err_t power_adc_init(void);

/**
 * @brief Realiza leitura com multisampling + filtro EMA e converte para corrente RMS (Amperes).
 *
 * @param[out] out_current_a Ponteiro para armazenar a corrente estimada (0.0 a APP_SENSOR_MAX_CURRENT_A).
 */
esp_err_t power_adc_read_current(float *out_current_a);

#endif /* POWER_ADC_H */
