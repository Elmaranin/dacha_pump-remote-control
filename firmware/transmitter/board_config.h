#pragma once
//
// Field transmitter board: Waveshare RP2350-Zero (same bare board as the
// receiver). Battery-powered handheld remote — no display.
//
//   nRF24L01+ : SPI1 (GP10-14; moved off SPI0 — this board's GP2-7 pads are flaky)
//   2x WS2812 : one data line, daisy-chained:
//                 LED0 = link/heartbeat/sending status
//                 LED1 = battery level
//   1x button : sends PUMP_TOGGLE
//   battery   : 1S Li-ion/LiPo sensed on an ADC pin behind a 2:1 divider
//
// Build modes (set at configure time; default = prod):
//   prod (default)    on-board GP16 LED undriven; boots immediately.
//   -DDEV=1           also mirror the LED0 status onto the on-board GP16 LED, so
//                     a bare dev board shows status without the external chain.
//   -DDEV=1 -DDEBUG=1 additionally wait at boot for the USB serial monitor (see
//                     PRC_DEBUG in main.c), so no boot log is lost.
// PRC_DEV / PRC_DEBUG are defined by CMake; this header just holds the pins they
// use. The external chain, button and battery sense are identical in both modes.
//
// The two status LEDs are external, chained on RGB_LED_PIN so they're visible on
// the enclosure. In prod the on-board GP16 LED is left unused (powers up off).
//

// This handheld's identity (carried in the payload, not the radio address).
// NOTE: the dev-lcd unit also defaults to node 1 — change one if you run both.
#define MY_NODE_ID   1

// ---- nRF24L01+ (SPI1) ----------------------------------------------------
// This board's SPI0 pad region (GP2-7) has an intermittent joint — the radio
// only works there when the PCB is flexed. Confirmed by A/B test: identical
// wiring on SPI1 (GP10-14) is rock-solid, so the radio lives on SPI1 here.
// Valid SPI1 pins on RP2350: SCK {10,14,26}, TX/MOSI {11,15,27},
// RX/MISO {8,12,28}. CSN/CE can be any free GPIO. (GP26 avoided: battery ADC.)
#define NRF_SPI_PORT    spi1
#define NRF_SPI_BAUD    (8 * 1000 * 1000)   // 8 MHz; nRF24 tops out at 10 MHz
#define NRF_PIN_SCK     10                   // SPI1 SCK
#define NRF_PIN_MOSI    11                   // SPI1 TX -> radio MOSI
#define NRF_PIN_MISO    12                   // SPI1 RX <- radio MISO
#define NRF_PIN_CSN     13                   // chip select (driver-managed)
#define NRF_PIN_CE      14                   // RX/TX enable
// The module's IRQ pin is left unconnected (the driver polls STATUS over SPI).

// ---- status LEDs: two WS2812 chained on one data line --------------------
// External LEDs (not the on-board GP16). Wire GP0 -> LED0.DIN, LED0.DOUT ->
// LED1.DIN; power both from 3V3 + GND. PIO-driven via status_led.c.
#define RGB_LED_PIN        0    // WS2812 data line for the chain
#define STATUS_LED_COUNT   2    // LED0 = status, LED1 = battery
#define WS2812_RGB_ORDER   0    // 0 = GRB (standard WS2812), 1 = RGB

// On-board WS2812 (RP2350-Zero, GP16). DEV builds mirror the LED0 status onto it
// (status_led_init_mirror); prod never touches it.
#define ONBOARD_LED_PIN        16
#define ONBOARD_LED_RGB_ORDER  0    // 0 = GRB (standard WS2812)

// ---- command button ------------------------------------------------------
// Single push-button, active-low with an internal pull-up. A press sends
// PUMP_TOGGLE. Wire the button between BTN_PIN and GND. Used in BOTH prod and
// dev.
//
// NOTE: the on-board BOOT button is NOT usable as a runtime input on this
// dual-core SMP build — it doubles as the QSPI flash chip-select, and reading it
// can hard-fault the core executing from flash. So even in dev you wire a real
// button to BTN_PIN; the Zero has no other on-board momentary input.
#define BTN_PIN            1

// ---- battery sense (ADC) -------------------------------------------------
// 1S Li-ion/LiPo (~3.0-4.2 V) read on an ADC pin through a 2:1 resistor divider
// (e.g. 100k/100k, or 220k/220k + 100nF for lower idle drain). RP2350 ADC pins:
// GP26=ADC0, GP27=ADC1, GP28=ADC2, GP29=ADC3; ADC ref is 3.3 V, 12-bit.
//   v_bat_mv = adc_raw * 3300 / 4096 * BAT_DIVIDER
#define BAT_ADC_GPIO       26      // GP26
#define BAT_ADC_CHANNEL    0       // ADC0 (= GP26 - 26)
#define BAT_DIVIDER        2.081f    // (R_top + R_bot) / R_bot
#define BAT_FULL_MV        4200    // 100% (fully charged 1S Li-ion)
#define BAT_EMPTY_MV       3300    // 0% (usable cutoff; protect circuit kicks in lower)
#define BAT_SAMPLE_MS      10000    // how often ledTask re-reads the pack voltage
#define BAT_OVERSAMPLE     64      // ADC reads averaged per sample (noise / sqrt(N))
#define BAT_EMA_SHIFT      2       // extra time smoothing: new = (old*3 + sample)/4

// ---- startup -------------------------------------------------------------
// Battery device: don't stall on boot waiting for a USB serial monitor (it's
// usually running off the pack, untethered). USB logging still works when
// attached. This bounded wait is used in prod and plain dev builds; 0 = none.
//
// A DEBUG build (-DDEV=1 -DDEBUG=1) ignores this and blocks until the monitor
// connects instead (see the PRC_DEBUG branch in main.c) — "waited mode".
#define STARTUP_LOG_WAIT_MS   0
