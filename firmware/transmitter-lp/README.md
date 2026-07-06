# transmitter-lp — low-power field transmitter

A battery-life-first variant of [`../transmitter`](../transmitter). **Same board
(RP2350-Zero), same pins, same on-air protocol** — only the firmware structure
changes. The stock `transmitter` build stays untouched; this is a separate
`transmitter-lp.uf2` target.

## Why it's separate

The stock firmware never sleeps: SMP FreeRTOS with a 1 kHz tick keeps the core
awake ~100 % of the time (~20–35 mA). This variant is restructured so the MCU is
idle almost always and only wakes to transmit.

## Design

- **Single-core FreeRTOS + tickless idle** (see `FreeRTOSConfig.h`). SMP tickless
  is barely supported on RP2350; single-core tickless is well-trodden, and a pump
  remote doesn't need the second core. This is the same idea as STM32 tickless +
  STOP, using the RP2350's sleep instead.
- **One event-driven task.** It blocks on a task notification with a long timeout:
  - timeout (`LP_IDLE_POLL_MS`, default 15 s) → send a STATUS poll,
  - button press (GPIO **interrupt**, not polling) → send PUMP_TOGGLE immediately.
  Between events it's blocked, so the idle task can suppress the tick and sleep.
- **On-board LED only**, blinked briefly per send (`LP_LED_BLINK_MS`), dark otherwise.

## Staged plan

| Stage | What | Status |
|-------|------|--------|
| 1 | Event-driven single task + tickless idle (WFI-class sleep) | **this scaffold** |
| 2 | Power the radio down between sends (`nrf24_power_down/up` — currently TODO stubs in the driver) | pending |
| 3 | Deeper RP2350 **SLEEP/DORMANT** via a custom `portSUPPRESS_TICKS_AND_SLEEP` + AON/powman timer | pending |

## Hardware notes / floors

Firmware can sleep the MCU + radio to µA, but the board sets the floor:

- **On-board WS2812 ≈ 1 mA even dark** — caps average current unless power-gated
  (MOSFET on its VCC). ~1 mA alone is still weeks–months on an 18650.
- **LDO quiescent current** = the other floor; a high-Iq LDO swamps MCU sleep.
- **LDO dropout** eats the bottom of the 1S range, hence `BAT_EMPTY_MV = 3500`.

## Build / flash

```sh
./build.sh          # builds all targets, including transmitter-lp
# flash build/transmitter-lp.uf2 (hold BOOTSEL, plug USB, copy)
```

Measure current (multimeter in series, or a PPK II) idle vs during a send to
verify each stage.
