/**
 * @file ssd1306_i2c.h
 * @brief Driver I2C (ESP-IDF v5 i2c_master) para display OLED SSD1306 128x64.
 */

#ifndef SSD1306_I2C_H
#define SSD1306_I2C_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "app_types.h"

/**
 * @brief Inicializa o barramento I2C Fast-Mode (400 kHz) e configura o controlador SSD1306.
 */
esp_err_t ssd1306_init(void);

/**
 * @brief Renderiza a tela de supervisao local do EcoSwitch (Estado, Potencia, Energia, Temp e Rede).
 */
esp_err_t ssd1306_render_dashboard(const ecoswitch_state_t *state);

#endif /* SSD1306_I2C_H */
