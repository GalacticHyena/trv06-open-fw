# AVATTO TRV06 Open Firmware (`_TZE200_hvaxb2tc`)

Open-source replacement firmware for the **AVATTO TRV06** (Tuya `TS0601`, `_TZE200_hvaxb2tc`) Zigbee thermostatic radiator valve, targeting the **HC32L130F8UA** host MCU while keeping the stock Tuya **ZT5** Zigbee module and serial protocol.

## Features

- **Thermostat modes (`DP 2`):** `auto` (weekly schedule), `heat`, `off`
- **Direct valve position override (`DP 102` / `DP 103`):** `valve_position` (`0–100 %`, `0 % = fully open`, `100 % = fully closed`). Writing `valve_position` or enabling `manual_valve` overrides **all** automatic logic (PI regulation, weekly schedule, frost protection, and scale protection).
- **PI temperature regulation:** 10k NTC (`B3950`) measurement (`DP 5`) with calibration (`-9..+9 °C`, `DP 47`) and anti-chatter 5 %/10 % hysteresis.
- **Weekly schedule (`DP 28–34`):** 6 transitions per day (Mon–Sun) with Tuya `0x24` local time sync.
- **Frost protection (`DP 36`):** opens valve below `5 °C` and closes at `8 °C` when in `off` mode (disabled in `manual_valve` mode).
- **Scale protection (`DP 39`):** anti-calcification cycle every 14 days (fully opens valve for 30 s, displays `Ad`; disabled in `manual_valve` mode).
- **Battery monitoring (`DP 6` & `DP 35`):** internal 1.2 V BGR measurement of `AVCC` (`battery` % and `battery_low` `< 2.3 V`).
- **Local UI:** rotary knob (`0.5 °C` steps, leaves `manual_valve`), short press (shows valve opening `%`), 5 s hold (Zigbee pairing `PA`), child lock (`DP 7`, `LO`), NTC fault (`Er`), motor fault (`E1`/`E2`).
- **Deep sleep:** LPTIM 1 s tick + GPIO wake (`PA10` button, `PB01` Zigbee wake, `PB05`/`PB07` knob).
- **Zigbee OTA (`0x0C`/`0x0D`):** bootloader at `0x0000` + application at `0x1000`, supported directly via [z2m/trv06_open.mjs](z2m/trv06_open.mjs).

## Hardware Pinout (`HC32L130F8UA`)

| Function | Pin | Notes |
| --- | --- | --- |
| Zigbee UART (`ZT5`) | `PB00` / `PB11` | `LPUART0` 9600 8N1 |
| Zigbee `EN` / `WAKE` | `PA07` / `PB01` | `PA07` low = module enabled, `PB01` falling = wake MCU |
| Motor H-bridge | `PA08` / `PA09` | Current shunt on `PA05` (`AIN5`) |
| NTC thermistor | `PA04` (`AIN4`), `PB04` | `PB04` high = divider powered |
| Display (`AiP1616`) | `PA12` / `PB03` / `PA15`, `PA11` | `SPI0`, `PA11` low = display power |
| Button / Knob | `PA10`, `PB05` / `PB07` | Active-low button, quadrature `PCNT` knob |

## Building

Requires `arm-none-eabi-gcc`:

```sh
make
```

Outputs in `build/`:
- `build/full.bin` — bootloader + app for initial SWD flashing (`0x0000`)
- `build/trv06-2.2.0.ota.bin` — application image for Zigbee OTA

Prebuilt binaries are also available in [`releases/`](releases/).

## Zigbee2MQTT Setup

1. Copy [`z2m/trv06_open.mjs`](z2m/trv06_open.mjs) to `<zigbee2mqtt-data>/external_converters/` and restart Zigbee2MQTT.
2. For OTA updates, place `trv06-*.ota.bin` in `<zigbee2mqtt-data>/trv06/` and publish `{"mcu_update": "trv06-2.2.0.ota.bin"}` to `zigbee2mqtt/<device>/set`.
