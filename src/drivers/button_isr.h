/**
 * @file button_isr.h
 * @brief Driver de interruptor fisico por interrupcao de hardware (GPIO ISR) + debounce ISR-safe via FreeRTOS Timer.
 */

#ifndef BUTTON_ISR_H
#define BUTTON_ISR_H

#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

/**
 * @brief Configura o pino do botao com interrupcao de borda e timer de debounce (zero polling).
 *
 * @param event_queue Fila FreeRTOS para onde os eventos de clique curto/longo serao enviados.
 */
esp_err_t button_isr_init(QueueHandle_t event_queue);

#endif /* BUTTON_ISR_H */
