/**
 * @file ds18b20_1wire.h
 * @brief Driver bare-metal para protocolo 1-Wire e sensor termico Maxim DS18B20 com validacao CRC-8.
 *
 * Implementado diretamente a partir do Datasheet DS18B20 (Maxim Integrated / Analog Devices):
 * - Temporizacao de Reset (480 us) e deteccao de Presence Pulse (60-240 us)
 * - Slots de escrita/leitura de 60-70 us protegidos por spinlock em janelas criticas (< 15 us)
 * - Validacao polinomial CRC-8 (x^8 + x^5 + x^4 + 1, polinomio refletido 0x8C)
 * - Conversao nao-bloqueante para a CPU (yield para o scheduler FreeRTOS durante os 750 ms de ADC interno)
 */

#ifndef DS18B20_1WIRE_H
#define DS18B20_1WIRE_H

#include "esp_err.h"

/**
 * @brief Configura o barramento 1-Wire em modo Open-Drain e verifica presenca do DS18B20.
 */
esp_err_t ds18b20_init(void);

/**
 * @brief Dispara conversao termica (0x44), cede a CPU ao FreeRTOS durante a conversao
 *        e le o Scratchpad (9 bytes) validando o CRC-8.
 *
 * @param[out] out_temp_c Temperatura em graus Celsius (resolucao de 12 bits = 0.0625 C).
 */
esp_err_t ds18b20_read_temperature(float *out_temp_c);

#endif /* DS18B20_1WIRE_H */
