# EcoSwitch IoT — Módulo Smart Home Sustentável (ESP32 / ESP-IDF / FreeRTOS)

[![Firmware CI](https://github.com/claudioc0/ecoswitch-iot-firmware/actions/workflows/firmware-ci.yml/badge.svg)](https://github.com/claudioc0/ecoswitch-iot-firmware/actions/workflows/firmware-ci.yml)

Firmware embarcado em **C (ESP-IDF v5.x)** para um módulo inteligente de automação residencial focado em **eficiência energética, segurança elétrica e operação *offline-first***. O projeto integra medição de corrente/potência, corte automático de cargas em *standby* (*vampire power*), monitoramento térmico de borne via protocolo **1-Wire** implementado a partir do datasheet, interface local **I2C** e telemetria/comando remoto via **Wi-Fi + MQTT**.

> **Simulação 100% reproduzível:** Inclui esquemático completo para o simulador **Wokwi** (`diagram.json` + `wokwi.toml`) integrado ao **PlatformIO**, permitindo validar sensores, proteções e conexão real a broker MQTT sem necessidade imediata da bancada física.

![Demonstração do EcoSwitch: acionamento, trip por sobrecorrente, proteção térmica e corte automático de standby](docs/demo.gif)

*Animação ilustrativa do comportamento do firmware (tempo acelerado). As telas do OLED reproduzem a fonte e o layout do driver `ssd1306_i2c.c`.*

---

## Principais Funcionalidades

- **Controle Local Determinístico (Zero Polling):** Interruptor físico tratado por interrupção externa (`GPIO_INTR_ANYEDGE`) com *debounce* assíncrono e *ISR-safe* via timer do FreeRTOS (`xTimerResetFromISR`), diferenciando clique curto (acionamento/rearme) e clique longo ($\ge 1{,}2\text{ s}$ para alternar o Modo Eco).
- **Sustentabilidade — Corte Automático de Standby (*Eco Mode*):** Monitora continuamente a potência ativa ($P = V_{\text{RMS}} \times I_{\text{RMS}}$) e desliga automaticamente cargas esquecidas em faixa de consumo fantasma ($1{,}0\text{ W}$ a $15{,}0\text{ W}$) após janela configurável.
- **Intertravamento de Segurança Elétrica e Térmica:**
  - **Sobrecorrente:** Desarme imediato (*trip*) enviado com prioridade máxima (`xQueueSendToFront`) caso a corrente ultrapasse o limite configurado (padrão $16{,}0\text{ A}$, ajustável remotamente via MQTT).
  - **Sobretemperatura no Borne:** Monitoramento contínuo via sensor digital **DS18B20 (1-Wire)** para detecção de aquecimento por mau contato em conexões ($> 65{,}0\text{ }^\circ\text{C}$), exigindo histerese térmica de $5{,}0\text{ }^\circ\text{C}$ antes de permitir o rearme.
- **Persistência em Flash (NVS):** Acumulador de energia consumida ($\text{Wh}$), status do Modo Eco e limite de corrente sobrevivem a quedas de energia, com cadência controlada de gravação para preservar ciclos de escrita da memória Flash.
- **Conectividade Resiliente (*Offline-First*):** Pilha Wi-Fi Station orientada a eventos (`esp_event`) com reconexão não-bloqueante e cliente **ESP-MQTT** configurado com *Last Will and Testament (LWT)* retido. O controle físico e todas as proteções locais permanecem 100% operacionais mesmo sem rede.

---

## Arquitetura de Software (FreeRTOS)

```mermaid
flowchart LR
    subgraph Hardware["Perifericos ESP32"]
        BTN["Botao Fisico (GPIO 27)"]
        ADC["Sensor Corrente (ADC1_CH6 / GPIO 34)"]
        OW["DS18B20 Temp (1-Wire / GPIO 4)"]
        WIFI["Wi-Fi STA + MQTT Broker"]
        REL["Rele + LEDs (GPIO 26, 33, 25)"]
        OLED["Display SSD1306 (I2C / GPIO 21, 22)"]
        FLASH["Flash NVS"]
    end

    subgraph RTOS["Nucleo FreeRTOS"]
        ISR["GPIO ISR + FreeRTOS Timer Debounce"]
        Q[("Event Queue (16 msgs)")]
        CTRL["control_task (Prio 6)"]
        SENS["sensor_task (Prio 5)"]
        TELEM["telemetry_task (Prio 4)"]
        DISP["display_task (Prio 3)"]
        MTX{{"State Mutex (Snapshot < 5 us)"}}
    end

    BTN -->|Borda| ISR -->|Evento Clique| Q
    WIFI -->|Comando JSON| Q
    ADC -->|Multisampling + EMA| SENS
    OW -->|Scratchpad + CRC-8| SENS
    SENS -->|Trip Prioritario| Q
    SENS -->|Atualiza Grandezas| MTX
    Q --> CTRL
    CTRL <-->|Estado / Interlock| MTX
    CTRL --> REL
    CTRL -->|30s / Mudanca| FLASH
    MTX -->|Snapshot| DISP --> OLED
    MTX -->|Snapshot| TELEM --> WIFI
```

### Escalonamento de Tasks e Prevenção de Inversão de Prioridade

| Task | Prioridade | Core | Período / Gatilho | Responsabilidade |
| :--- | :---: | :---: | :--- | :--- |
| `control_task` | **6** (Alta) | 1 | Orientada a `Queue` + tick de `250 ms` | Máquina de estados principal, acionamento do relé, *interlock* de falhas, corte *Eco Standby* e gravação NVS. |
| `sensor_task` | **5** | 1 | `500 ms` | Aquisição `ADC1` (16 amostras + filtro EMA), integração temporal de energia ($\text{Wh}$) via `esp_timer_get_time()` e leitura `1-Wire`. |
| `telemetry_task` | **4** | 0 | `5000 ms` | Publicação de telemetria JSON no broker MQTT e logs estruturados na `UART0`. |
| `display_task` | **3** (Baixa) | 1 | `500 ms` | Renderização do framebuffer `128x64` no display OLED SSD1306 via barramento `I2C` a `400 kHz`. |

> **Decisão de Projeto (*Snapshot Pattern*):** Nenhuma operação lenta de I/O (transmissão `I2C`, publicação `MQTT` ou `nvs_commit` na SPI Flash) ocorre dentro da seção crítica do `s_state_mutex`. As tasks copiam uma estrutura local (`ecoswitch_state_t`) retendo o Mutex por menos de $5\text{ }\mu\text{s}$, eliminando gargalos e inversão de prioridade sobre a malha de proteção.

---

## Pinagem e Decisões Baseadas no Datasheet do ESP32

| Pino ESP32 | Função no Circuito | Periférico / Modo | Justificativa Técnica (ESP32 Datasheet / TRM) |
| :--- | :--- | :--- | :--- |
| **GPIO 34** | Entrada do Sensor de Corrente | `ADC1_CH6` (12-bit, Atenuação 12 dB) | O bloco **ADC2** compartilha arbitragem de hardware com o rádio Wi-Fi e falha durante transmissões. O uso do **ADC1** garante leituras analógicas simultâneas ao Wi-Fi. Pinos `34-39` são *Input-Only* sem *pull-up* interno, evitando carga parasita no divisor analógico. |
| **GPIO 4** | Barramento de Dados DS18B20 | `1-Wire` (`GPIO_MODE_INPUT_OUTPUT_OD`) | Configurado em **Coletor Aberto (*Open-Drain*)** com resistor externo de $4{,}7\text{ k}\Omega$ para $3{,}3\text{ V}$. Evita chaveamento constante de direção do registrador GPIO e impede curto-circuito durante o *Presence Pulse* do escravo. |
| **GPIO 21 / 22** | Display OLED SSD1306 (`0x3C`) | `I2C_NUM_0` (`SDA` / `SCL` @ `400 kHz`) | Pinos nativos livres de funções de *boot strapping*, operando em *Fast-Mode* com filtragem digital de *glitch* habilitada no periférico `i2c_master`. |
| **GPIO 27** | Interruptor Físico / Rearme | `GPIO_MODE_INPUT` + *Pull-up* interno | Possui *pull-up* interno configurável (ao contrário dos GPIOs `34-39`) e suporte a interrupção em ambas as bordas para medir tempo de retenção. |
| **GPIO 26** | Acionamento do Módulo Relé | `GPIO_MODE_OUTPUT` | Livre de *strapping* de boot (evitando `GPIO 0, 2, 12, 15`). O registrador de nível lógico é pré-carregado em `0` antes de habilitar o buffer de saída para impedir *chattering* do relé na energização. |
| **GPIO 33 / 25** | LEDs Verde (Eco/Carga) e Vermelho (Trip) | `GPIO_MODE_OUTPUT` | Sinalização visual imediata de estado operacional e desarme de proteção. |

---

## Implementação de Protocolo via Datasheet: 1-Wire + CRC-8 (`ds18b20_1wire.c`)

Em vez de depender de bibliotecas externas prontas, o driver do sensor **Maxim DS18B20** foi escrito diretamente a partir das tabelas de temporização do fabricante:

1. **Inicialização:** Pulso de *Reset* em nível baixo por $480\text{ }\mu\text{s}$, liberação do barramento e amostragem do *Presence Pulse* em $70\text{ }\mu\text{s}$.
2. **Slots de Escrita/Leitura ($60\text{--}70\text{ }\mu\text{s}$):** Janelas críticas menores que $15\text{ }\mu\text{s}$ são protegidas por `portENTER_CRITICAL(&s_onewire_mux)` para impedir que preempções corrompam a amostragem do bit.
3. **Conversão Amigável ao RTOS:** Após o comando `0x44` (*Convert T*), a task executa `vTaskDelay(pdMS_TO_TICKS(760))`, cedendo 100% da CPU às demais tarefas enquanto o ADC interno de 12 bits do sensor realiza a conversão térmica.
4. **Integridade de Dados:** Os 8 primeiros bytes do *Scratchpad* (`0xBE`) são validados contra o 9º byte usando o polinômio **CRC-8 Maxim** ($x^8 + x^5 + x^4 + 1$, refletido `0x8C`), descartando leituras corrompidas por ruído eletromagnético do chaveamento do relé.

---

## Contrato de Comunicação MQTT

- **Broker padrão (simulação):** `mqtt://broker.hivemq.com:1883`
- **Tópico de Status / LWT (Retained, QoS 1):** `smartly_demo/ecoswitch/status`
  - Online: `{"status":"online"}` | Queda abrupta (LWT): `{"status":"offline"}`
- **Tópico de Telemetria (a cada 5 s):** `smartly_demo/ecoswitch/telemetry`

```json
{
  "relay": "ON",
  "eco_mode": true,
  "fault": "NONE",
  "voltage_v": 127.0,
  "current_a": 4.25,
  "power_w": 539.8,
  "energy_wh": 12.480,
  "temp_c": 31.50,
  "max_current_a": 16.0,
  "eco_cutoffs": 1,
  "uptime_s": 145
}
```

- **Tópico de Comandos (QoS 1):** `smartly_demo/ecoswitch/cmd`
  - Ligar / Desligar / Alternar: `{"relay":"ON"}`, `{"relay":"OFF"}`, `{"relay":"TOGGLE"}` (ou strings simples `ON`, `OFF`, `TOGGLE`)
  - Rearmar proteção após falha: `{"reset_fault":true}` (ou `RESET`)
  - Configurar Modo Eco Standby: `{"eco_mode":true}` ou `{"eco_mode":false}`
  - Alterar limite de sobrecorrente em tempo real: `{"max_current":12.5}`

---

## Como Compilar e Simular (VS Code + PlatformIO + Wokwi)

### Pré-requisitos
1. Instale o **VS Code** e adicione as extensões **PlatformIO IDE** e **Wokwi Simulator**.
2. Ative a licença gratuita da extensão Wokwi (`F1` -> `Wokwi: Request a New License`).

### Passo a Passo
1. Abra a pasta `ecoswitch-iot-firmware` no VS Code.
2. Compile o firmware com o PlatformIO (`PlatformIO: Build` ou ícone `✓` na barra inferior). O binário será gerado em `.pio/build/esp32dev/firmware.bin` (a primeira compilação baixará automaticamente o toolchain do ESP-IDF v5).
3. Abra o arquivo `diagram.json` ou pressione `F1` -> `Wokwi: Start Simulator`.

### Roteiro de Testes Interativos na Simulação
1. **Acionamento Local:** Clique no botão azul (`GPIO 27`). O relé fechará contato, o LED verde acenderá e o display OLED passará a exibir corrente, potência ($\text{W}$) e integração de energia ($\text{Wh}$).
2. **Teste de Desarme por Sobrecorrente (*Trip*):** Com o relé ligado, gire o potenciômetro (`GPIO 34`) acima de **80%** ($> 16{,}0\text{ A}$). O relé desarmará instantaneamente, o LED vermelho acenderá e o OLED exibirá `!! TRIP:SOBRECORR !!`. Reduza o potenciômetro e dê um clique curto no botão azul (ou envie `RESET` via MQTT) para rearmar.
3. **Teste de Proteção Térmica com Histerese (`1-Wire`):** Clique sobre o sensor `DS18B20` no Wokwi e suba a temperatura para **$70\text{ }^\circ\text{C}$**. O sistema entrará em `!! TRIP:SOBRETEMP !!` e recusará tentativas de rearme até que a temperatura baixe para $\le 60{,}0\text{ }^\circ\text{C}$ ($65\text{ }^\circ\text{C} - 5\text{ }^\circ\text{C}$ de histerese).
4. **Teste de Sustentabilidade (*Eco Standby*):** Ajuste o potenciômetro próximo ao mínimo (~$0{,}05\text{ A}$ a $0{,}10\text{ A}$, equivalente a ~$6\text{--}12\text{ W}$) com o relé ligado. A última linha do OLED iniciará a contagem regressiva `ECO CORTE EM: 30s` e desligará a tomada automaticamente ao zerar.
5. **Controle Remoto MQTT ao Vivo:** Conecte qualquer cliente MQTT (ex.: *MQTT Explorer* ou *HiveMQ Websocket Client*) em `broker.hivemq.com:1883`, assine `smartly_demo/ecoswitch/#` e publique `{"relay":"TOGGLE"}` em `smartly_demo/ecoswitch/cmd`.

---

## Integração Contínua (CI) Hardware + Software e Code Review

O repositório conta com um pipeline automatizado no **GitHub Actions** (`.github/workflows/firmware-ci.yml`) executado a cada `push` ou `Pull Request`:

1. **Verificação Cruzada Hardware $\leftrightarrow$ Firmware (`scripts/validate_hardware_map.py`):** Analisa estaticamente `src/config/app_config.h` e cruza os macros `GPIO_NUM_*` e `ADC1` contra a *netlist* do esquemático `diagram.json`, bloqueando o build caso haja pino desconectado no circuito ou uso acidental de *strapping pins* do ESP32 (`GPIO 0, 2, 12, 15`) no acionamento do relé.
2. **Build Determinístico ESP-IDF v5 (Política *Zero-Warning*):** Compila o projeto completo via PlatformIO em container Linux com cache de toolchain e reprova o pipeline caso o GCC emita qualquer *warning* (`-Wall -Wextra`) nos módulos em `src/`.
3. **Publicação de Artefatos e Padronização de PRs:** Anexa automaticamente os binários compilados (`firmware.bin`, `firmware.elf`, `bootloader.bin`, `partitions.bin`) prontos para download/simulação e aplica checklist de revisão embarcada via `.github/pull_request_template.md`.

---

## Estrutura do Repositório

```text
ecoswitch-iot-firmware/
├── .github/
│   ├── workflows/firmware-ci.yml  # Pipeline CI: validacao HW/SW + build ESP-IDF zero-warning + artefatos
│   └── pull_request_template.md   # Checklist de Code Review para sistemas embarcados/RTOS
├── scripts/
│   └── validate_hardware_map.py   # Verificador automatizado de consistencia C (#define) vs diagram.json
├── CMakeLists.txt                 # Projeto raiz CMake (ESP-IDF)
├── platformio.ini              # Configuracao PlatformIO (ESP32 + ESP-IDF v5 + flags rigorosas -Wall -Wextra)
├── sdkconfig.defaults          # Tick FreeRTOS de 1000 Hz e logs coloridos
├── wokwi.toml                  # Integracao de binarios ELF/BIN com o simulador Wokwi
├── diagram.json                # Esquemático virtual completo (ESP32, OLED I2C, DS18B20 1-Wire, Rele, ADC, Botao)
└── src/
    ├── CMakeLists.txt          # Registro de componentes e dependencias explicitas do ESP-IDF v5
    ├── main.c                  # Orquestracao das 4 tasks FreeRTOS, fila de eventos e Snapshot Mutex
    ├── config/
    │   └── app_config.h        # Pinagem justificada via Datasheet, limites eletricos e topicos MQTT
    ├── types/
    │   └── app_types.h         # Maquina de estados, codigos de falha e eventos RTOS
    ├── drivers/
    │   ├── button_isr.c/.h     # Interrupcao GPIO + debounce ISR-safe via FreeRTOS Timer
    │   ├── relay_gpio.c/.h     # Acionamento anti-glitch do rele e LEDs indicadores
    │   ├── power_adc.c/.h      # Leitura ADC1 Oneshot + calibracao Line Fitting + filtro EMA
    │   ├── ds18b20_1wire.c/.h  # Protocolo 1-Wire Master em Open-Drain + validacao CRC-8
    │   └── ssd1306_i2c.c/.h    # Controlador OLED 128x64 usando driver/i2c_master.h
    └── services/
        ├── storage_nvs.c/.h    # Persistencia de energia (Wh) e configuracoes em Flash NVS
        └── mqtt_manager.c/.h   # Wi-Fi STA assincrono + cliente ESP-MQTT com Last Will (LWT)
```
