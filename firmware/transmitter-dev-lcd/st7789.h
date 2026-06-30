#pragma once
#include <stdint.h>
#include <stdbool.h>

// Minimal ST7789V3 driver for the Waveshare RP2350-LCD-1.47-A.
// SPI0 + a DMA channel for the full-frame blit.

// Build an RGB565 value already byte-swapped for the panel (MSB first on the
// wire), so the framebuffer can be DMA'd straight out as a byte stream.
static inline uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
	uint16_t c = (uint16_t)((r & 0xF8) << 8) | (uint16_t)((g & 0xFC) << 3) | (b >> 3);
	return (uint16_t)((c >> 8) | (c << 8));
}

void st7789_init(void);
void st7789_set_backlight(bool on);

// Push a full LCD_WIDTH*LCD_HEIGHT RGB565 framebuffer to the panel.
void st7789_blit(const uint16_t *fb);
