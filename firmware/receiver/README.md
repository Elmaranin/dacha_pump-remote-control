# firmware/receiver

Pump-side device — **Waveshare RP2350-Zero**. Built as the `receiver` target by
the top-level `CMakeLists.txt`.

Responsibilities:

- Listen on the receiver address; decode `prc_command_t`.
- Drive the pump relay/contactor (ON / OFF / TOGGLE, optional run-timer) via
  `PUMP_RELAY_PIN`.
- Report `prc_status_t` back in the nRF24 ack payload.
- Stream activity over **USB-CDC serial** so you can watch it from the PC.
- Local safety (dry-run / overcurrent) → `PRC_PUMP_FAULT` (future).

Files:

- `main.c` — FreeRTOS task: radio listen loop, command handling, pump output,
  serial logging.
- `board_config.h` — this board's pin map (nRF24 on SPI0, pump relay, RGB LED).

The radio HAL glue is shared in `../common/nrf24_pico_hal.c`; the shared driver
and protocol come from `../../lib/nrf24` and `../../lib/prc-protocol`. Wiring:
[`docs/wiring.md`](docs/wiring.md).

> Scaffolding: the nRF24 driver is still a stub, so `main.c` *simulates* an
> incoming command stream (clearly marked) to exercise the decode → actuate →
> status → log pipeline. Swap `sim_receive_command()` for real
> `nrf24_available()` / `nrf24_read()` once the driver is implemented.
