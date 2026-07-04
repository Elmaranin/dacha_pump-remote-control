# Wiring — field transmitter (RP2350-Zero)

The battery-powered field handheld — the **same bare RP2350-Zero** as the
receiver, no display. See [`docs/wiring.md`](../../../docs/wiring.md) for the shared
**nRF24L01+ module pinout** and **power/decoupling** rules first. Pins below come
from [`board_config.h`](../board_config.h).

## nRF24L01+ (SPI1)

**7 wires.** Unlike the receiver, this board runs its nRF24 on **SPI1
(GP10–GP14)**: its SPI0 pad region (GP2–GP7) has an intermittent joint — the
radio only worked there while the PCB was flexed. An A/B test showed identical
wiring on SPI1 is rock-solid, so the transmitter lives on SPI1. (The receiver
still uses SPI0.)

| nRF24 pin | Signal | RP2350 GPIO | board_config macro |
|-----------|--------|-------------|--------------------|
| 1 | GND  | GND            | —             |
| 2 | VCC  | **3V3** (not 5V!) | —          |
| 3 | CE   | GPIO 14        | `NRF_PIN_CE`  |
| 4 | CSN  | GPIO 13        | `NRF_PIN_CSN` |
| 5 | SCK  | GPIO 10        | `NRF_PIN_SCK` (SPI1 SCK) |
| 6 | MOSI | GPIO 11        | `NRF_PIN_MOSI` (SPI1 TX) |
| 7 | MISO | GPIO 12        | `NRF_PIN_MISO` (SPI1 RX) |

Pin 8 (IRQ) is left unconnected — the driver polls the radio's `STATUS` register
over SPI, so no GPIO is assigned to it. Valid SPI1 pins: SCK `{10,14,26}`,
TX/MOSI `{11,15,27}`, RX/MISO `{8,12,28}` (`GP26` is skipped — it's the battery ADC).

## Status LEDs — two WS2812, daisy-chained

Two **external** WS2812 on a single data line (the on-board GP16 LED is unused —
these go on the enclosure where you can see them). Data flows in then down the
chain: `GP0 → LED0.DIN`, `LED0.DOUT → LED1.DIN`. Power both from 3V3 + GND.

```
   RP2350-Zero                 LED0 (status)        LED1 (battery)
   GPIO 0  ──── DIN ─┬───────► [WS2812] DOUT ─────► [WS2812] DOUT ─ (n/c)
   3V3     ──────────┴── VCC ──┘  │            VCC ──┘  │
   GND     ─────────────── GND ───┘            GND ─────┘
```

| Function | GPIO | board_config macro | Notes |
| --- | --- | --- | --- |
| WS2812 data | 0 | `RGB_LED_PIN` | drives the 2-LED chain (`STATUS_LED_COUNT = 2`) |
| On-board WS2812 | 16 | `ONBOARD_LED_PIN` | **dev builds only** — mirrors LED0 |

**LED0 — link/heartbeat/send:** **solid red** = this board's nRF24 not found (not
connected) · green = connected (last packet acked) · **red heartbeat** =
transmitting but no ack. The "live" states **pulse** once per transmit
(heartbeat); a **white** flash marks a command sent.

**LED1 — battery:** green > 50% · amber 20–50% · red < 20% · blinking red < 10%.

**On-board LED (GP16) — dev builds only.** A `DEV=1` build also drives the
RP2350-Zero's on-board WS2812 with a copy of **LED0** (status), so a bare dev
board shows the link status even with no external LEDs wired. In a **prod** build
the on-board LED is never driven (it powers up off). It needs no wiring — it's
already on the board. See **Build modes** in
[`README.md`](../README.md#build-modes).

> A 100 nF decoupling cap across each WS2812's VCC–GND is good practice. WS2812
> are 5 V parts but run fine on 3.3 V data + 3.3 V power; if you ever power the
> LEDs from 5 V you'd need level-shifting on the data line (not the case here).

## Command button

A single momentary push-button. A press sends `PUMP_TOGGLE`.

| Function | GPIO | board_config macro | Notes |
| --- | --- | --- | --- |
| Button | 1 | `BTN_PIN` | active-low; wire between GP1 and GND |

Internal pull-up is enabled in firmware, so no external resistor is needed —
just the button from `GP1` to `GND`. The same external button is used in **both**
prod and dev.

> **Why not the on-board BOOT button?** On the RP2350-Zero the BOOT button doubles
> as the QSPI flash chip-select. Reading it at runtime can hard-fault the core
> that's executing from flash on this dual-core SMP build, so it's **not** usable
> as a command input (the dev-lcd unit uses a rotary encoder for the same reason).
> The Zero has no other on-board momentary input, so you wire a real button to
> `GP1` even on a dev board. Prod never reads BOOT either.

## Battery sense (ADC)

Powered from a **1S Li-ion/LiPo** pack (~3.0–4.2 V). The RP2350 ADC reference is
3.3 V, so the pack voltage is read through a **2:1 divider** that keeps the ADC
node under 3.3 V (4.2 V → 2.1 V).

```
   V_BAT ──[ R_top ]──┬──[ R_bot ]── GND
                      │
                      └──────────────► GP26 / ADC0   (+ optional 100 nF to GND)
```

| Function | GPIO | board_config macro | Notes |
| --- | --- | --- | --- |
| Battery sense | 26 | `BAT_ADC_GPIO` / `BAT_ADC_CHANNEL` (ADC0) | divided pack voltage |

- **Divider:** `R_top = R_bot` for a ÷2 ratio (`BAT_DIVIDER = 2.0`). With
  **100 kΩ/100 kΩ** the divider draws ~21 µA at 4.2 V — always on. Use
  **220 kΩ/220 kΩ** to roughly halve that; add a **100 nF** cap at the ADC node
  so the sample-and-hold settles with the higher source impedance.
- **Thresholds:** `BAT_FULL_MV = 4200` (100%), `BAT_EMPTY_MV = 3300` (0%, usable
  cutoff). Adjust in `board_config.h` for a different chemistry/cell count, and
  resize the divider so the ADC node never exceeds 3.3 V.
- Firmware: `v_bat_mv = adc_raw · 3300 / 4096 · BAT_DIVIDER`, sampled every
  `BAT_SAMPLE_MS`.

> ⚠️ Feed the divider from the **raw pack** (before any board regulator) so the
> reading reflects the actual battery, and never let the ADC node exceed 3.3 V.
