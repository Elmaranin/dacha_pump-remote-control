#include "st7789.h"
#include "board_config.h"

#include "pico/stdlib.h"
#include "hardware/spi.h"
#include "hardware/dma.h"
#include "hardware/gpio.h"

static int s_dma_ch = -1;

static inline void cs_low(void)  { gpio_put(LCD_PIN_CS, 0); }
static inline void cs_high(void) { gpio_put(LCD_PIN_CS, 1); }
static inline void dc_cmd(void)  { gpio_put(LCD_PIN_DC, 0); }
static inline void dc_data(void) { gpio_put(LCD_PIN_DC, 1); }

static void wr_cmd(uint8_t cmd) {
	dc_cmd();
	cs_low();
	spi_write_blocking(LCD_SPI_PORT, &cmd, 1);
	cs_high();
}

static void wr_data(const uint8_t *data, size_t n) {
	dc_data();
	cs_low();
	spi_write_blocking(LCD_SPI_PORT, data, n);
	cs_high();
}

static inline void wr_data8(uint8_t d) { wr_data(&d, 1); }

void st7789_set_backlight(bool on) {
	gpio_put(LCD_PIN_BL, on ? 1 : 0);
}

void st7789_init(void) {
	// SPI bus
	spi_init(LCD_SPI_PORT, LCD_SPI_BAUD);
	spi_set_format(LCD_SPI_PORT, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
	gpio_set_function(LCD_PIN_CLK, GPIO_FUNC_SPI);
	gpio_set_function(LCD_PIN_DIN, GPIO_FUNC_SPI);

	// Manually-driven control lines
	gpio_init(LCD_PIN_CS);  gpio_set_dir(LCD_PIN_CS, GPIO_OUT);  gpio_put(LCD_PIN_CS, 1);
	gpio_init(LCD_PIN_DC);  gpio_set_dir(LCD_PIN_DC, GPIO_OUT);  gpio_put(LCD_PIN_DC, 1);
	gpio_init(LCD_PIN_RST); gpio_set_dir(LCD_PIN_RST, GPIO_OUT); gpio_put(LCD_PIN_RST, 1);
	gpio_init(LCD_PIN_BL);  gpio_set_dir(LCD_PIN_BL, GPIO_OUT);  gpio_put(LCD_PIN_BL, 0);

	if (s_dma_ch < 0)
		s_dma_ch = dma_claim_unused_channel(true);

	// Hardware reset
	gpio_put(LCD_PIN_RST, 1); sleep_ms(50);
	gpio_put(LCD_PIN_RST, 0); sleep_ms(50);
	gpio_put(LCD_PIN_RST, 1); sleep_ms(50);

	// Init sequence transcribed from Waveshare's official LCD_1in47.c. The
	// power / VCOM / gamma block (0xB2..0xE1) is NOT optional on this ST7789V3
	// glass: without it the panel powers up dark and shows nothing.
	wr_cmd(0x11); sleep_ms(120);        // SLPOUT

	wr_cmd(0x36); wr_data8(0x00);       // MADCTL = HORIZONTAL orientation (172x320)
	wr_cmd(0x3A); wr_data8(0x05);       // COLMOD = 16 bpp (RGB565)

	wr_cmd(0xB2);                       // PORCTRL (porch control)
	{ uint8_t d[] = {0x0C, 0x0C, 0x00, 0x33, 0x33}; wr_data(d, sizeof d); }
	wr_cmd(0xB7); wr_data8(0x35);       // GCTRL  (gate control)
	wr_cmd(0xBB); wr_data8(0x35);       // VCOMS
	wr_cmd(0xC0); wr_data8(0x2C);       // LCMCTRL
	wr_cmd(0xC2); wr_data8(0x01);       // VDVVRHEN
	wr_cmd(0xC3); wr_data8(0x13);       // VRHS
	wr_cmd(0xC4); wr_data8(0x20);       // VDVS
	wr_cmd(0xC6); wr_data8(0x0F);       // FRCTRL2 (frame rate)
	wr_cmd(0xD0);                       // PWCTRL1
	{ uint8_t d[] = {0xA4, 0xA1}; wr_data(d, sizeof d); }
	wr_cmd(0xD6); wr_data8(0xA1);
	wr_cmd(0xE0);                       // PVGAMCTRL (positive gamma)
	{ uint8_t d[] = {0xF0, 0x00, 0x04, 0x04, 0x04, 0x05, 0x29, 0x33,
					 0x3E, 0x38, 0x12, 0x12, 0x28, 0x30}; wr_data(d, sizeof d); }
	wr_cmd(0xE1);                       // NVGAMCTRL (negative gamma)
	{ uint8_t d[] = {0xF0, 0x07, 0x0A, 0x0D, 0x0B, 0x07, 0x28, 0x33,
					 0x3E, 0x36, 0x14, 0x14, 0x29, 0x32}; wr_data(d, sizeof d); }

	wr_cmd(0x21);                       // INVON  — IPS panels need inversion on
	wr_cmd(0x11); sleep_ms(120);        // SLPOUT (again, per Waveshare sequence)
	wr_cmd(0x29); sleep_ms(50);         // DISPON

	st7789_set_backlight(true);
}

static void set_full_window(void) {
	const uint16_t xs = LCD_X_OFFSET;
	const uint16_t xe = LCD_X_OFFSET + LCD_WIDTH  - 1;
	const uint16_t ys = LCD_Y_OFFSET;
	const uint16_t ye = LCD_Y_OFFSET + LCD_HEIGHT - 1;
	uint8_t d[4];

	wr_cmd(0x2A);                        // CASET (columns)
	d[0] = xs >> 8; d[1] = xs & 0xFF; d[2] = xe >> 8; d[3] = xe & 0xFF;
	wr_data(d, 4);

	wr_cmd(0x2B);                        // RASET (rows)
	d[0] = ys >> 8; d[1] = ys & 0xFF; d[2] = ye >> 8; d[3] = ye & 0xFF;
	wr_data(d, 4);

	wr_cmd(0x2C);                        // RAMWR
}

void st7789_blit(const uint16_t *fb) {
	set_full_window();

	dc_data();
	cs_low();

	dma_channel_config c = dma_channel_get_default_config(s_dma_ch);
	channel_config_set_transfer_data_size(&c, DMA_SIZE_8);
	channel_config_set_dreq(&c, spi_get_dreq(LCD_SPI_PORT, true));
	channel_config_set_read_increment(&c, true);
	channel_config_set_write_increment(&c, false);

	dma_channel_configure(
		s_dma_ch, &c,
		&spi_get_hw(LCD_SPI_PORT)->dr,          // dest: SPI data register
		(const uint8_t *)fb,                    // src : framebuffer bytes
		(size_t)LCD_WIDTH * LCD_HEIGHT * 2,     // 2 bytes/pixel
		true);

	// NOTE: this blocks the calling task until the blit finishes. The natural
	// next step is to swap this for a DMA-complete IRQ that gives a task
	// notification, so the core is free during the ~1 ms transfer.
	dma_channel_wait_for_finish_blocking(s_dma_ch);
	while (spi_is_busy(LCD_SPI_PORT))
		tight_loop_contents();

	cs_high();
}
