# Wiring — bench transmitter (RP2350-LCD-1.47-A)

The **dev/bench** handheld — a **Waveshare RP2350-LCD-1.47-A** with an ST7789 LCD
and a rotary encoder. See [`docs/wiring.md`](../../../docs/wiring.md) for the shared
**nRF24L01+ module pinout** and **power/decoupling** rules first. Pins below come
from [`board_config.h`](../board_config.h).

## nRF24L01+ (SPI1)

This board puts the radio on **SPI1**, because SPI0 is taken by the LCD.
Important: **GP10–15 are NOT broken out** on this board, so the radio uses the
**exposed right-side header** (the SPI1 alt-functions land on GP26/27/28). Same
module, same **7 wires**, same power notes (3V3 + decoupling cap).

| nRF24 pin | Signal | RP2350 GPIO | board_config macro |
|-----------|--------|-------------|--------------------|
| 1 | GND  | GND            | —             |
| 2 | VCC  | **3V3** (not 5V!) | —          |
| 3 | CE   | GPIO 9         | `NRF_PIN_CE`  |
| 4 | CSN  | GPIO 25        | `NRF_PIN_CSN` |
| 5 | SCK  | GPIO 26        | `NRF_PIN_SCK` (SPI1 SCK) |
| 6 | MOSI | GPIO 27        | `NRF_PIN_MOSI` (SPI1 TX) |
| 7 | MISO | GPIO 28        | `NRF_PIN_MISO` (SPI1 RX) |

`CE`/`CSN`/`SCK`/`MOSI`/`MISO` are all on the exposed right-side header; power
comes from `3V3` + `GND` on the left rail. **Pin 8 (IRQ)** is left unconnected —
the driver polls the radio's `STATUS` register over SPI, so no GPIO is assigned
to it. Valid SPI1 choices on the RP2350: SCK `{10,14,26}`, TX/MOSI `{11,15,27}`,
RX/MISO `{8,12,28}`.

## LCD + encoder + status LED

| Function | GPIO | board_config macro | Notes |
| --- | --- | --- | --- |
| LCD DC | 16 | `LCD_PIN_DC` | ST7789, on SPI0 |
| LCD CS | 17 | `LCD_PIN_CS` | |
| LCD SCK | 18 | `LCD_PIN_CLK` | SPI0 SCK |
| LCD MOSI | 19 | `LCD_PIN_DIN` | SPI0 TX |
| LCD RST | 20 | `LCD_PIN_RST` | |
| LCD backlight | 21 | `LCD_PIN_BL` | |
| Status LED | 22 | `RGB_LED_PIN` | on-board WS2812 |
| Encoder A (CLK) | 2 | `ENC_PIN_A` | rotary encoder (left header) [^enc] |
| Encoder B (DT) | 3 | `ENC_PIN_B` | quadrature |
| Encoder SW | 4 | `ENC_PIN_SW` | push button (active-low) |

[^enc]: A rotary encoder with push-button on the left-side header. A/B/SW are all
active-low with internal pull-ups; wire the encoder's `+` to 3V3 and `-`/GND to
GND. Rotate to pick the command (shown under the status), press to send it. The
on-board **BOOT** button can't be used as an input: it's the QSPI flash CS, and
reading it at runtime hard-faults the other core on this dual-core SMP build.
