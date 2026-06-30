#include "nrf24_pico_hal.h"
#include "board_config.h"

#include <stdarg.h>
#include <stdio.h>

#include "pico/stdlib.h"
#include "hardware/spi.h"
#include "hardware/gpio.h"

// ---- nrf24_hal_t callbacks ------------------------------------------------
// CSN is driven by the driver via set_csn (do NOT toggle it here).

static void hal_spi_transfer(const uint8_t *tx, uint8_t *rx, size_t len)
{
	if (tx && rx) {
		spi_write_read_blocking(NRF_SPI_PORT, tx, rx, len);
	} else if (tx) {
		spi_write_blocking(NRF_SPI_PORT, tx, len);
	} else if (rx) {
		spi_read_blocking(NRF_SPI_PORT, 0xFF, rx, len);
	}
}

static void hal_set_ce(bool high)  { gpio_put(NRF_PIN_CE,  high ? 1 : 0); }
static void hal_set_csn(bool high) { gpio_put(NRF_PIN_CSN, high ? 1 : 0); }
static void hal_delay_us(uint32_t us) { sleep_us(us); }

// Driver trace -> USB-CDC serial. vprintf so the driver can format with args.
static void hal_log(const char *fmt, va_list ap) { vprintf(fmt, ap); }

void nrf24_pico_hal_init_pins(void)
{
	spi_init(NRF_SPI_PORT, NRF_SPI_BAUD);
	spi_set_format(NRF_SPI_PORT, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
	gpio_set_function(NRF_PIN_SCK,  GPIO_FUNC_SPI);
	gpio_set_function(NRF_PIN_MOSI, GPIO_FUNC_SPI);
	gpio_set_function(NRF_PIN_MISO, GPIO_FUNC_SPI);

	// CSN idles high (deselected), CE idles low (standby).
	gpio_init(NRF_PIN_CSN); gpio_set_dir(NRF_PIN_CSN, GPIO_OUT); gpio_put(NRF_PIN_CSN, 1);
	gpio_init(NRF_PIN_CE);  gpio_set_dir(NRF_PIN_CE,  GPIO_OUT); gpio_put(NRF_PIN_CE,  0);

	// IRQ is active-low data-ready; polled by the driver for now.
	gpio_init(NRF_PIN_IRQ); gpio_set_dir(NRF_PIN_IRQ, GPIO_IN); gpio_pull_up(NRF_PIN_IRQ);
}

const nrf24_hal_t *nrf24_pico_hal(void)
{
	static const nrf24_hal_t hal = {
		.spi_transfer = hal_spi_transfer,
		.set_ce       = hal_set_ce,
		.set_csn      = hal_set_csn,
		.delay_us     = hal_delay_us,
		.log          = hal_log,
		.context      = NULL,
	};
	return &hal;
}
