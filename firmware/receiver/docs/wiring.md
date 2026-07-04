# Wiring — receiver (RP2350-Zero)

Pump-side device. See [`docs/wiring.md`](../../../docs/wiring.md) for the shared
**nRF24L01+ module pinout** and the **power/decoupling** rules — read those first.
Pins below come straight from [`board_config.h`](../board_config.h).

## nRF24L01+ (SPI0)

**7 wires.**

| nRF24 pin | Signal | RP2350 GPIO | board_config macro |
|-----------|--------|-------------|--------------------|
| 1 | GND  | GND            | —             |
| 2 | VCC  | **3V3** (not 5V!) | —          |
| 3 | CE   | GPIO 3         | `NRF_PIN_CE`  |
| 4 | CSN  | GPIO 5         | `NRF_PIN_CSN` |
| 5 | SCK  | GPIO 6         | `NRF_PIN_SCK` (SPI0 SCK) |
| 6 | MOSI | GPIO 7         | `NRF_PIN_MOSI` (SPI0 TX) |
| 7 | MISO | GPIO 4         | `NRF_PIN_MISO` (SPI0 RX) |

**Leave pin 8 (IRQ) unconnected.** It maps to `GPIO 2` (`NRF_PIN_IRQ`) but the
driver polls the radio's `STATUS` register over SPI instead of using the
interrupt — nothing reads the pin. Wire it only if you switch to an
interrupt-driven driver later.

`CSN` and `CE` are plain GPIOs driven by the software driver; only `SCK`, `MOSI`
and `MISO` must sit on valid **SPI0** pins: SCK `{2,6,18,22}`, TX/MOSI
`{3,7,19,23}`, RX/MISO `{0,4,16,20}`.

## Other connections

| Function | GPIO | board_config macro | Notes |
| --- | --- | --- | --- |
| Pump relay | 8 | `PUMP_RELAY_PIN` | active-high (`PUMP_RELAY_ACTIVE`); drives the pump contactor |
| Status LED | 16 | `RGB_LED_PIN` | on-board WS2812 — amber=boot, green=radio OK, red=fault |

The RP2350-Zero's single on-board WS2812 is on GPIO 16 (`WS2812_RGB_ORDER = 0`,
standard GRB).
