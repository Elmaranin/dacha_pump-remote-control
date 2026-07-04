# firmware/transmitter

The **field** remote — a battery-powered **Waveshare RP2350-Zero** (the same bare
board as the receiver), no display. Built as the `transmitter` target by the
top-level `CMakeLists.txt` → `transmitter.uf2`.

Same radio behaviour as the bench unit ([`../transmitter-dev-lcd`](../transmitter-dev-lcd)),
but the LCD + rotary encoder are replaced by **one button** and **two WS2812 LEDs**.

Responsibilities:

- Poll `STATUS` periodically; send `PRC_CMD_PUMP_TOGGLE` on a button press.
- Read the `prc_status_t` ack payload and derive link state + signal strength
  from the auto-ack / auto-retransmit count.
- Show link + battery state on the two LEDs (no screen):

| LED | Meaning |
| --- | --- |
| **LED0** (status) | **solid red** = this board's nRF24 not found (not connected) · **green** = connected (last packet acked) · **red heartbeat** = transmitting but no ack. The "live" states **pulse** once per transmit (heartbeat); a **white** flash marks a command sent. |
| **LED1** (battery) | **green** > 50% · **amber** 20–50% · **red** < 20% · **blinking red** < 10%. |

Files:

- `main.c` — FreeRTOS `radioTask` (send + collect status, copied from the bench
  unit), `buttonTask` (debounced TOGGLE button), and `ledTask` (sole owner of the
  WS2812 chain; renders LED0 link/heartbeat + LED1 battery, samples the ADC).
- `board_config.h` — RP2350-Zero pin map: nRF24 on **SPI1** (GP10–14; moved off
  SPI0 because this board's GP2–GP7 pads are intermittent), the 2× WS2812 data
  line, the button, and the battery ADC + divider.

The radio HAL glue is shared in `../common/nrf24_pico_hal.c`; the WS2812 driver in
`../common/status_led.c`; the protocol + driver in `../../lib/`.

Wiring: see [`docs/wiring.md`](docs/wiring.md) (radio, the two LEDs, the button,
and the **battery divider**).

## Build modes

The image builds in **prod** (default) or **dev**, selected at configure time.
Pass the flags as env vars to `build.sh` or directly to CMake; they affect only
the `transmitter` target.

| Build | Command | On-board GP16 LED | Boot serial |
| --- | --- | --- | --- |
| **prod** | `./build.sh` | off (undriven) | immediate boot |
| **dev** | `DEV=1 ./build.sh` | **mirrors LED0 status** | immediate boot |
| **dev + debug** | `DEV=1 DEBUG=1 ./build.sh` | mirrors LED0 status | **waits for USB monitor** |

- **`DEV=1`** (`PRC_DEV`): the board's on-board WS2812 (GP16) duplicates the LED0
  link/heartbeat status via `status_led_init_mirror()`, so a bare dev board shows
  status even without the external LED chain wired. In prod GP16 is never driven
  (powers up off).
- **`DEBUG=1`** (`PRC_DEBUG`, only with `DEV=1`): boot blocks until a USB serial
  monitor connects ("waited mode"), so the boot log is never lost. Without it,
  boot is immediate (`STARTUP_LOG_WAIT_MS`, 0 by default).

The **command button is the external `BTN_PIN` (GP1) in every mode** — the
on-board BOOT button is never used (it can't be; see
[`docs/wiring.md`](docs/wiring.md#command-button)).

> Powered from a **1S Li-ion/LiPo** pack. The pack voltage is read on an ADC pin
> through a 2:1 divider; thresholds and the divider ratio live in `board_config.h`.
> By default `STARTUP_LOG_WAIT_MS = 0` so it boots immediately when untethered.
