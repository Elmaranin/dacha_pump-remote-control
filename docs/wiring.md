# Wiring — overview

How the classic **8-pin nRF24L01+** module connects to each RP2350 board, plus the
power rules common to all of them. Every board is an RP2350, so only the physical
pin *positions* on the silkscreen change — the GPIO assignments come from each
board's `board_config.h`.

## Per-board pages

Each board's wiring lives next to its firmware:

| Board | Role | Radio bus | Page |
| --- | --- | --- | --- |
| RP2350-Zero | **receiver** (pump side) | SPI0 | [`firmware/receiver/docs/wiring.md`](../firmware/receiver/docs/wiring.md) |
| RP2350-Zero | **field transmitter** (battery, 2× WS2812) | SPI1 | [`firmware/transmitter/docs/wiring.md`](../firmware/transmitter/docs/wiring.md) |
| RP2350-LCD-1.47-A | **bench transmitter** (LCD + encoder) | SPI1 | [`firmware/transmitter-dev-lcd/docs/wiring.md`](../firmware/transmitter-dev-lcd/docs/wiring.md) |

```
   [field transmitter: RP2350-Zero]                [receiver: RP2350-Zero]
        button + 2× WS2812        ── nRF24L01+ ──►    ──► pump relay
                                     2.4 GHz           USB serial logs ──► PC
   [bench transmitter: RP2350-LCD-1.47-A]
        LCD: status + signal      ── nRF24L01+ ──►
```

## The module

The standard module (Nordic nRF24L01+ + 16 MHz crystal + PCB antenna) has a
**2×4, 0.1″** header. Pin 1 is the corner marked on the silk (`VCC`/`GND`
corner):

```
        ┌───────────────┐
   IRQ  │ 8           7 │  MISO
   MOSI │ 6           5 │  SCK
   CSN  │ 4           3 │  CE
   VCC  │ 2           1 │  GND     ◄── pin 1
        └───────────────┘
         (header, viewed from the top / component side)
```

`CSN` and `CE` are plain GPIOs driven by the software driver; only `SCK`, `MOSI`
and `MISO` must sit on a valid hardware-SPI pin. **Pin 8 (IRQ)** is left
unconnected on every board: the driver polls the radio's `STATUS` register over
SPI instead of using the interrupt, so nothing reads the pin. Wire it only if you
switch to an interrupt-driven driver later (lower latency / power).

Valid SPI pins on the RP2350:

| Bus | SCK | TX / MOSI | RX / MISO |
| --- | --- | --- | --- |
| SPI0 | `{2,6,18,22}` | `{3,7,19,23}` | `{0,4,16,20}` |
| SPI1 | `{10,14,26}` | `{11,15,27}` | `{8,12,28}` |

## ⚠️ Power — read before plugging in

- **3.3 V only.** Wire `VCC` to the board's `3V3` output. The nRF24 is **not 5 V
  tolerant** — 5 V on `VCC` will destroy it. (The *logic* pins are 5 V tolerant on
  inputs, but there's no reason to feed 5 V anywhere here since the RP2350 is a
  3.3 V part.)
- **Decoupling cap.** These modules brown-out on transmit-current spikes when fed
  from a weak 3V3 rail. Solder a **10 µF** (electrolytic or ceramic) capacitor
  directly across the module's `VCC`–`GND` pins. This is the single most common
  fix for "the radio sees nothing / resets randomly."
- The bare module draws little average current; the on-board 3V3 regulator
  handles it fine with the cap in place.

For everything beyond the radio — pump relay, status LEDs, the button, the LCD,
the rotary encoder, and the **battery divider** on the field transmitter — see the
per-board page above.
