# firmware/transmitter-dev-lcd

The **bench/dev** remote — a **Waveshare RP2350-LCD-1.47-A** handheld with an
ST7789 LCD and a rotary encoder. Built as the `transmitter-dev-lcd` target by the
top-level `CMakeLists.txt` → `transmitter-dev-lcd.uf2`.

> This is the development unit (full on-screen UI for debugging). The **field**
> remote that runs in the real install is the screenless, battery-powered
> [`../transmitter`](../transmitter) (button + 2× WS2812). Both speak the same
> protocol to the receiver.

Each unit can be given a unique `node_id` at build time (`-DPRC_NODE_ID=…`) —
currently `MY_NODE_ID` in `main.c`.

Responsibilities:

- Periodically send `prc_command_t` (STATUS, and ON / OFF / TOGGLE on a button
  press) to the receiver.
- Read the `prc_status_t` ack payload and show pump state on the LCD.
- Show the link / transmit status and **signal strength** on the ST7789 LCD.

Files:

- `main.c` — FreeRTOS `radioTask` (send + collect status) and `uiTask`
  (framebuffer rendering: status band, `On`/`OFF`/`Err` 7-segment readout, and
  a 5-bar signal icon + percentage).
- `st7789.c` / `.h` — minimal ST7789V3 driver (SPI0 + DMA blit), from the
  reference project.
- `board_config.h` — LCD pins (SPI0) + nRF24 pins (SPI1, on the unused SD
  header).

The radio HAL glue is shared in `../common/nrf24_pico_hal.c`; the shared driver
and protocol come from `../../lib/nrf24` and `../../lib/prc-protocol`. Wiring:
[`docs/wiring.md`](docs/wiring.md).

> Scaffolding: the nRF24 driver is still a stub, so `radioTask` *simulates* the
> send/ack exchange (clearly marked) — link state, pump state and signal
> strength are synthesised to drive the UI. Replace that block with real
> `nrf24_write()` + ack-payload decode, and derive signal strength from
> `OBSERVE_TX.ARC_CNT` / `RPD`, once the driver is implemented.
