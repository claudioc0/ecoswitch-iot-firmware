/**
 * @file power_adc.c
 * @brief Implementacao da leitura de corrente via ADC1 (compativel com Wi-Fi simultaneo).
 */

#include "power_adc.h"
#include "app_config.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_idf_version.h"
#include "esp_log.h"

static const char *TAG = "POWER_ADC";

#if ESP_IDF_VERSION < ESP_IDF_VERSION_VAL(5, 2, 0)
#define APP_ADC_ATTEN ADC_ATTEN_DB_11
#else
#define APP_ADC_ATTEN ADC_ATTEN_DB_12
#endif

static adc_oneshot_unit_handle_t s_adc_handle = NULL;
static adc_cali_handle_t s_cali_handle = NULL;
static bool s_calibrated = false;
static bool s_ema_initialized = false;
static float s_ema_current_a = 0.0f;

esp_err_t power_adc_init(void)
{
    const adc_oneshot_unit_init_cfg_t unit_cfg = {
        .unit_id = APP_ADC_UNIT,
    };
    ESP_ERROR_CHECK(adc_oneshot_new_unit(&unit_cfg, &s_adc_handle));

    const adc_oneshot_chan_cfg_t chan_cfg = {
        .atten = APP_ADC_ATTEN,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    ESP_ERROR_CHECK(adc_oneshot_config_channel(s_adc_handle, APP_ADC_CHANNEL, &chan_cfg));

#if ADC_CALI_SCHEME_LINE_FITTING_SUPPORTED
    const adc_cali_line_fitting_config_t cali_cfg = {
        .unit_id = APP_ADC_UNIT,
        .atten = APP_ADC_ATTEN,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    if (adc_cali_create_scheme_line_fitting(&cali_cfg, &s_cali_handle) == ESP_OK) {
        s_calibrated = true;
        ESP_LOGI(TAG, "ADC1_CH%d calibrado via Line Fitting (eFuse Vref)", APP_ADC_CHANNEL);
    }
#endif

    if (!s_calibrated) {
        ESP_LOGW(TAG, "ADC1_CH%d operando com conversao linear nominal (3300 mV)", APP_ADC_CHANNEL);
    }
    return ESP_OK;
}

esp_err_t power_adc_read_current(float *out_current_a)
{
    if (out_current_a == NULL || s_adc_handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    /* Multisampling recomendado pela Espressif para atenuar variancia de conversao SAR */
    int32_t raw_acc = 0;
    for (int i = 0; i < APP_ADC_SAMPLES; ++i) {
        int sample = 0;
        esp_err_t err = adc_oneshot_read(s_adc_handle, APP_ADC_CHANNEL, &sample);
        if (err != ESP_OK) {
            return err;
        }
        raw_acc += sample;
    }
    const int raw_avg = (int)(raw_acc / APP_ADC_SAMPLES);

    int voltage_mv = 0;
    if (s_calibrated) {
        ESP_ERROR_CHECK(adc_cali_raw_to_voltage(s_cali_handle, raw_avg, &voltage_mv));
    } else {
        voltage_mv = (raw_avg * 3300) / 4095;
    }

    /* No ESP32 com atenuacao de 12 dB, o Line Fitting satura proximo a ~3100-3300 mV */
    if (voltage_mv < 25) {
        voltage_mv = 0; /* Zona morta (deadband) para eliminar offset residual em zero */
    } else if (voltage_mv > 3150) {
        voltage_mv = 3150;
    }

    const float instant_a = ((float)voltage_mv / 3150.0f) * APP_SENSOR_MAX_CURRENT_A;

    if (!s_ema_initialized) {
        s_ema_current_a = instant_a;
        s_ema_initialized = true;
    } else {
        s_ema_current_a = (APP_ADC_EMA_ALPHA * instant_a) +
                          ((1.0f - APP_ADC_EMA_ALPHA) * s_ema_current_a);
    }

    if (s_ema_current_a < 0.05f) {
        s_ema_current_a = 0.0f;
    }

    *out_current_a = s_ema_current_a;
    return ESP_OK;
}
