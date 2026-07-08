#include "status_led.h"

#include "board_config.h"
#include "pico/stdlib.h"
#include "hardware/pio.h"
#include "ws2812.pio.h"

// WS2812 data rate.
#define WS2812_FREQ_HZ 800000.0f

// Brightness of the canned status colours, 0-255 per channel (the WS2812 PWM
// range; 255 = full brightness, up to ~40 mA per pixel at full white). WS2812s
// are very bright — ~20/255 is plenty for a status light. A board can override
// this in its board_config.h.
#ifndef MAX_LED_LEVEL
#define MAX_LED_LEVEL 20u
#endif

static PIO  s_pio = pio0;
static uint s_sm;
static bool s_ready = false;
static bool s_rgb_order = false;   // false = GRB (standard), true = RGB
static uint8_t s_count = 1;        // number of chained pixels

// Staged frame, raw per channel (packed at show() time so a mirror output with a
// different colour order can re-pack the same pixel correctly).
static uint8_t s_r[STATUS_LED_MAX_PIXELS];
static uint8_t s_g[STATUS_LED_MAX_PIXELS];
static uint8_t s_b[STATUS_LED_MAX_PIXELS];

// The PIO program is shared by the main chain and the optional mirror; load it
// once and reuse the offset for both state machines.
static bool s_prog_loaded = false;
static uint s_prog_offset;

// Optional mirror: a single WS2812 on its own state machine that always shows
// pixel 0 (the status pixel). Used in dev builds for the on-board LED.
static bool s_mirror_ready = false;
static uint s_mirror_sm;
static bool s_mirror_rgb_order = false;

static uint32_t pack(uint8_t r, uint8_t g, uint8_t b, bool rgb_order)
{
	// Most WS2812 are GRB; some boards wire an RGB-order part (R/G swapped).
	return rgb_order
		? (((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b)   // RGB
		: (((uint32_t)g << 16) | ((uint32_t)r << 8) | (uint32_t)b);  // GRB
}

static uint load_program(void)
{
	if (!s_prog_loaded) {
		s_prog_offset = pio_add_program(s_pio, &ws2812_program);
		s_prog_loaded = true;
	}
	return s_prog_offset;
}

void status_led_init_count(uint32_t pin, bool rgb_order, uint8_t count)
{
	s_rgb_order = rgb_order;
	if (count < 1) count = 1;
	if (count > STATUS_LED_MAX_PIXELS) count = STATUS_LED_MAX_PIXELS;
	s_count = count;

	int sm = pio_claim_unused_sm(s_pio, false);
	if (sm < 0) {
		return; // no free state machine; leave the LED disabled rather than fault
	}
	s_sm = (uint)sm;
	ws2812_program_init(s_pio, s_sm, load_program(), pin, WS2812_FREQ_HZ, false);
	s_ready = true;
	// No initial write here: the caller stages the first frame, and an extra
	// back-to-back frame would win the WS2812 latch over it (see status_led_show).
}

void status_led_init(uint32_t pin, bool rgb_order)
{
	status_led_init_count(pin, rgb_order, 1);
}

void status_led_init_mirror(uint32_t pin, bool rgb_order)
{
	s_mirror_rgb_order = rgb_order;
	int sm = pio_claim_unused_sm(s_pio, false);
	if (sm < 0) {
		return; // no free state machine; skip the mirror rather than fault
	}
	s_mirror_sm = (uint)sm;
	ws2812_program_init(s_pio, s_mirror_sm, load_program(), pin, WS2812_FREQ_HZ, false);
	s_mirror_ready = true;
}

void status_led_set_pixel(uint8_t index, uint8_t r, uint8_t g, uint8_t b)
{
	if (index >= s_count) {
		return;
	}
	s_r[index] = r;
	s_g[index] = g;
	s_b[index] = b;
}

void status_led_show(void)
{
	if (!s_ready && !s_mirror_ready) {
		return;
	}
	// Main chain: shift the whole frame out back-to-back; the first LED keeps the
	// first 24 bits and passes the rest down the chain. The PIO consumes the top
	// 24 bits of each word.
	if (s_ready) {
		for (uint8_t i = 0; i < s_count; i++) {
			pio_sm_put_blocking(s_pio, s_sm, pack(s_r[i], s_g[i], s_b[i], s_rgb_order) << 8u);
		}
	}
	// Mirror (own state machine, in parallel): just the status pixel.
	if (s_mirror_ready) {
		pio_sm_put_blocking(s_pio, s_mirror_sm,
							pack(s_r[0], s_g[0], s_b[0], s_mirror_rgb_order) << 8u);
	}
	// Hold the data line idle-low long enough to finish shifting these bits out
	// (~30us per pixel at 800kHz) and then latch (>50us reset). Without this, two
	// updates close together merge into one stream and the chain keeps only the
	// first frame. The main chain is the longest output; it bounds the wait.
	sleep_us(60u + (uint32_t)s_count * 40u);
}

void status_led_set(uint8_t r, uint8_t g, uint8_t b)
{
	status_led_set_pixel(0, r, g, b);
	status_led_show();
}

void status_led_off(void)     { status_led_set(0, 0, 0); }
void status_led_booting(void) { status_led_set(MAX_LED_LEVEL, MAX_LED_LEVEL / 2u, 0); } // amber
void status_led_ok(void)      { status_led_set(0, MAX_LED_LEVEL, 0); }                  // green
void status_led_error(void)   { status_led_set(MAX_LED_LEVEL, 0, 0); }                  // red
