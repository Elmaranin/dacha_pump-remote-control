#pragma once
//
// status_led — WS2812 (NeoPixel) status indicator(s) on one data line.
//
// One or more LEDs daisy-chained on a single GPIO, driven over PIO. The pin and
// chain length are configurable (each board passes its own RGB_LED_PIN, and the
// chained boards their STATUS_LED_COUNT). Colours are deliberately dim so the
// on-board LED isn't blinding.
//
// Single-LED boards (receiver, dev-lcd) use status_led_init + the semantic
// helpers below and never touch the per-pixel API. Multi-LED boards init with
// status_led_init_count, then build a frame with status_led_set_pixel(...) and
// push it with status_led_show().
//
#include <stdbool.h>
#include <stdint.h>

// Most boards use a single LED; this caps the per-pixel frame buffer.
#define STATUS_LED_MAX_PIXELS  8

// Claim a PIO state machine and drive a chain of `count` WS2812 on `pin`. Call
// once at boot, before the scheduler starts. Safe no-op if a state machine
// can't be claimed. `rgb_order`: false = GRB (standard WS2812), true = RGB
// (some boards swap R/G). `count` is clamped to STATUS_LED_MAX_PIXELS.
void status_led_init_count(uint32_t pin, bool rgb_order, uint8_t count);

// Convenience: a single-LED chain (count = 1). Back-compat for the bare boards.
void status_led_init(uint32_t pin, bool rgb_order);

// Stage one pixel's colour in the frame buffer (0..255 per channel, used as-is).
// Out-of-range `index` is ignored. Nothing lights until status_led_show().
void status_led_set_pixel(uint8_t index, uint8_t r, uint8_t g, uint8_t b);

// Shift the whole staged frame out to the chain and latch it.
void status_led_show(void);

// Optional second output: drive a single WS2812 on `pin` that mirrors pixel 0
// (the status pixel) on every status_led_show(). Used by dev builds to light the
// board's on-board LED alongside the external chain, so a bare board still shows
// status. Claims a second PIO state machine; safe no-op if none is free. Call
// once at boot, after status_led_init* and before the scheduler starts.
void status_led_init_mirror(uint32_t pin, bool rgb_order);

// Set pixel 0 to an arbitrary colour and show it immediately (0..255 per
// channel). Convenient for single-LED boards.
void status_led_set(uint8_t r, uint8_t g, uint8_t b);

// Semantic states.
void status_led_off(void);      // idle / unknown
void status_led_booting(void);  // amber — initializing
void status_led_ok(void);       // green — radio up, waiting for a transmitter
void status_led_error(void);    // red   — a fault (e.g. no nRF24 detected)
