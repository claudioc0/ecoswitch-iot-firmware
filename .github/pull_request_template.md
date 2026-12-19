## Resumo da Alteração
<!-- Descreva de forma objetiva o que mudou (nova feature, correcao de bug, ajuste de driver/periferico) e o motivo. -->

## Tipo de Mudança
- [ ] `feat`: Nova funcionalidade de firmware / protocolo
- [ ] `fix`: Correção de bug, timing ou condição de corrida
- [ ] `refactor`: Melhoria modular sem alterar comportamento externo
- [ ] `docs` / `ci`: Documentação técnica ou automação de build

## Checklist de Code Review (Engenharia de Firmware)
- [ ] **Compilação Limpa:** Build no ESP-IDF v5 (`pio run`) sem nenhum *warning* nos arquivos de `src/` (`-Wall -Wextra`).
- [ ] **Integração HW/SW:** `python scripts/validate_hardware_map.py` executado com sucesso (pinos em `app_config.h` sincronizados com `diagram.json` e livres de *strapping pins* críticos).
- [ ] **Segurança de ISR & RTOS:** Nenhuma função bloqueante, alocação dinâmica ou log (`ESP_LOGx`) dentro de rotinas de interrupção (`IRAM_ATTR`), e nenhum I/O lento (`I2C`, `MQTT`, `NVS`) executado segurando o `s_state_mutex`.
- [ ] **Validação Prática:** Testado no simulador Wokwi (ou bancada física) cobrindo operação normal e estados de falha (*Overcurrent* / *Overtemperature*).
