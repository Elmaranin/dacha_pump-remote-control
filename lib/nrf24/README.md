# lib/nrf24

Platform-agnostic **nRF24L01+** driver shared by every device in this repo.

No Pico SDK / CMSIS / HAL here. The firmware passes an `nrf24_hal_t` with four
callbacks — `spi_transfer`, `set_ce`, `set_csn`, `delay_us` — and the same
driver runs on any MCU (and on a PC host for tests).

## Files

| File          | Purpose                                            |
| ------------- | -------------------------------------------------- |
| `nrf24.h`     | Public API + the `nrf24_hal_t` platform interface. |
| `nrf24_reg.h` | nRF24L01+ register map / command set (constants).  |
| `nrf24.c`     | Implementation (currently stubbed — see TODOs).    |

## Using it from a firmware project

Add this folder to the include path and compile `nrf24.c`, then implement the
four HAL callbacks with your MCU's SPI/GPIO/delay. In this repo that's done once
for both boards in [`firmware/common/nrf24_pico_hal.c`](../../firmware/common/nrf24_pico_hal.c),
using the Pico SDK:

```c
// Pico SDK glue (pins come from each board_config.h):
static void prc_spi(const uint8_t *tx, uint8_t *rx, size_t len) {
    if (tx && rx) spi_write_read_blocking(NRF_SPI_PORT, tx, rx, len);
    else if (tx)  spi_write_blocking(NRF_SPI_PORT, tx, len);
    else if (rx)  spi_read_blocking(NRF_SPI_PORT, 0xFF, rx, len);
}
static void prc_ce(bool h)  { gpio_put(NRF_PIN_CE,  h); }
static void prc_csn(bool h) { gpio_put(NRF_PIN_CSN, h); }
static void prc_delay(uint32_t us) { sleep_us(us); }

static const nrf24_hal_t hal = {
    .spi_transfer = prc_spi, .set_ce = prc_ce,
    .set_csn = prc_csn, .delay_us = prc_delay,
};

nrf24_t radio;
nrf24_init(&radio, &hal);
```

## Status

The register helpers and API surface are in place, but the radio sequencing
(init / write / read / ack payloads) is still **stubbed** (`nrf24_is_present()`
returns false, reads/writes are no-ops). Both firmware images therefore
*simulate* the link for now. Implementing the sequencing here is the next step;
nothing in the firmware HAL needs to change when you do.
