#pragma once
//
// Low-power field transmitter: Waveshare RP2350-Zero. Same hardware as the
// `transmitter` build, but the firmware is restructured for battery life:
// single-core FreeRTOS + tickless idle, event-driven radio (send on a slow
// timer or a button press, sleep in between), radio powered down between sends,
// and the on-board LED blinked only briefly on activity.
//
// Pins mirror the `transmitter` build so the same wiring works. The external
// WS2812 chain is NOT used here — LP status is a brief blink on the on-board LED.
//

#define MY_NODE_ID   1

// ---- nRF24L01+ (SPI1) ----------------------------------------------------
// Same pins as the `transmitter` build (SPI0 pads on this board are flaky).
#define NRF_SPI_PORT    spi1
#define NRF_SPI_BAUD    (8 * 1000 * 1000)
#define NRF_PIN_SCK     10
#define NRF_PIN_MOSI    11
#define NRF_PIN_MISO    12
#define NRF_PIN_CSN     13
#define NRF_PIN_CE      14
// The module's IRQ pin is left unconnected (the driver polls STATUS over SPI).

// ---- status LED: on-board WS2812 only (GP16) -----------------------------
// LP uses just the on-board LED, blinked briefly on each send. It costs ~0.3 mA
// even dark (measured) — kept anyway: the status blinks are worth it. A MOSFET
// on its VCC could reclaim that without losing the LED.
#define RGB_LED_PIN        16   // on-board WS2812 on the RP2350-Zero
#define STATUS_LED_COUNT   1
#define WS2812_RGB_ORDER   0    // 0 = GRB (standard WS2812)
#define MAX_LED_LEVEL      100   // blink brightness, 0-255/channel (255 = full, ~40 mA at white)

// ---- command button ------------------------------------------------------
// Active-low with pull-up, between BTN_PIN and GND. A press wakes the radio task
// (GPIO interrupt) and sends PUMP_TOGGLE immediately.
#define BTN_PIN            1

// ---- battery sense (ADC) -------------------------------------------------
// 1S Li-ion (3.3-4.2 V) via a 2:1 divider on GP26/ADC0. Read occasionally.
#define BAT_ADC_GPIO       26
#define BAT_ADC_CHANNEL    0
#define BAT_DIVIDER        2.081f
#define BAT_FULL_MV        4200
#define BAT_EMPTY_MV       3500   // LDO can't hold 3V3 much below this (dropout)
#define BAT_GOOD_PCT       50     // cold-boot blink: charge >= this -> green
#define BAT_LOW_PCT        20     // cold-boot blink: charge < this -> red (between: blue)
#define BAT_OVERSAMPLE     64
#define BAT_EMA_SHIFT      2

// ---- low-power behaviour -------------------------------------------------
// How the LP loop paces itself. The radio task sleeps for LP_IDLE_POLL_MS
// between STATUS polls, or wakes early on a button press. Longer = less energy,
// slower status refresh. A button press is always sent immediately.
#define LP_IDLE_POLL_MS    15000   // send STATUS every 15 s when idle
#define LP_LED_BLINK_MS    120     // LED blink for a timer (STATUS) send
#define LP_LED_HOLD_MS     1000    // LED on-time for a button-triggered send (readable)
#define LP_BTN_DEBOUNCE_MS 120     // ignore button edges closer than this (swallows bounce)
#define LP_BATT_BLINKS     3       // cold-boot battery indication: number of blinks
#define LP_BATT_BLINK_MS   1000    // cold-boot battery indication: LED on-time per blink
#define LP_BATT_GAP_MS     300     // cold-boot battery indication: dark gap between blinks
