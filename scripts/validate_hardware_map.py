#!/usr/bin/env python3
"""
Validador de Integracao Continua Hardware <-> Firmware (EcoSwitch IoT).

Cruza automaticamente as definicoes de pinos em `src/config/app_config.h` com a netlist
do esquematico `diagram.json` (Wokwi), garantindo que:
1. Todos os componentes referenciados nas conexoes existam no circuito.
2. Todos os GPIOs configurados no firmware C estejam fisicamente conectados no esquematico.
3. Pinos criticos de boot-strapping do ESP32 (GPIO 0, 2, 12, 15) nao sejam usados no rele.
"""

from __future__ import annotations

import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
CONFIG_HEADER = ROOT / "src" / "config" / "app_config.h"
DIAGRAM_JSON = ROOT / "diagram.json"

# Mapeamento ADC1 -> GPIO no ESP32 classico (ESP32 Datasheet Table 4)
ADC1_CHANNEL_TO_GPIO = {
    0: 36,
    3: 39,
    4: 32,
    5: 33,
    6: 34,
    7: 35,
}

STRAPPING_PINS = {0, 2, 12, 15}


def main() -> int:
    if not CONFIG_HEADER.exists() or not DIAGRAM_JSON.exists():
        print("ERRO: Arquivos app_config.h ou diagram.json nao encontrados.", file=sys.stderr)
        return 1

    header_text = CONFIG_HEADER.read_text(encoding="utf-8")
    diagram = json.loads(DIAGRAM_JSON.read_text(encoding="utf-8"))

    # 1. Valida integridade estrutural da netlist do Wokwi
    part_ids = {part["id"] for part in diagram.get("parts", [])} | {"$serialMonitor"}
    esp_wired_gpios: set[int] = set()

    for conn in diagram.get("connections", []):
        for endpoint in conn[:2]:
            part_id, pin_name = endpoint.split(":", 1)
            if part_id not in part_ids:
                print(f"ERRO NETLIST: Componente inexistente '{part_id}' em '{endpoint}'", file=sys.stderr)
                return 1
            if part_id == "esp" and pin_name.startswith("D") and pin_name[1:].isdigit():
                esp_wired_gpios.add(int(pin_name[1:]))

    # 2. Extrai todos os APP_PIN_* definidos como GPIO_NUM_X no firmware C
    pin_macros = dict(
        re.findall(r"#define\s+(APP_PIN_\w+)\s+GPIO_NUM_(\d+)", header_text)
    )
    if not pin_macros:
        print("ERRO: Nenhum macro APP_PIN_* encontrado em app_config.h", file=sys.stderr)
        return 1

    firmware_gpios: dict[str, int] = {name: int(num) for name, num in pin_macros.items()}

    # Extrai canal ADC1 configurado
    adc_match = re.search(r"#define\s+APP_ADC_CHANNEL\s+ADC_CHANNEL_(\d+)", header_text)
    if adc_match:
        adc_ch = int(adc_match.group(1))
        if adc_ch not in ADC1_CHANNEL_TO_GPIO:
            print(f"ERRO DATASHEET: ADC1_CH{adc_ch} invalido para ESP32.", file=sys.stderr)
            return 1
        firmware_gpios["APP_ADC_CHANNEL"] = ADC1_CHANNEL_TO_GPIO[adc_ch]

    # 3. Regra de seguranca: Rele de potencia nao pode residir em pino de boot-strapping
    relay_gpio = firmware_gpios.get("APP_PIN_RELAY")
    if relay_gpio in STRAPPING_PINS:
        print(
            f"ERRO SEGURANCA: APP_PIN_RELAY usa GPIO {relay_gpio} (pino de boot-strapping do ESP32)!",
            file=sys.stderr,
        )
        return 1

    # 4. Verifica correspondencia 1:1 entre GPIOs do firmware e trilhas do esquematico
    missing_wires = [
        f"{macro} (GPIO {gpio})"
        for macro, gpio in firmware_gpios.items()
        if gpio not in esp_wired_gpios
    ]
    if missing_wires:
        print(
            "ERRO INTEGRACAO HW/SW: Pinos definidos no firmware sem conexao em diagram.json: "
            + ", ".join(missing_wires),
            file=sys.stderr,
        )
        return 1

    print(
        f"[HW/SW CI OK] {len(diagram['parts'])} componentes, {len(diagram['connections'])} conexoes "
        f"e {len(firmware_gpios)} GPIOs do ESP32 sincronizados entre C e esquematico!"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
