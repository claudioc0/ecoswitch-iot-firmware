/**
 * @file relay_gpio.h
 * @brief Controle seguro de GPIO para o rele de potencia e LEDs de sinalizacao.
 */

#ifndef RELAY_GPIO_H
#define RELAY_GPIO_H

#include <stdbool.h>
#include "esp_err.h"

/**
 * @brief Inicializa os pinos de saida garantindo estado seguro (desligado) antes de habilitar o driver.
 */
esp_err_t relay_gpio_init(void);

/**
 * @brief Aciona ou desliga o rele principal.
 */
void relay_gpio_set_state(bool turn_on);

/**
 * @brief Atualiza os LEDs indicadores locais (Verde = Carga/Eco, Vermelho = Falha/Trip).
 */
void relay_gpio_update_leds(bool relay_on, bool fault_active);

#endif /* RELAY_GPIO_H */
