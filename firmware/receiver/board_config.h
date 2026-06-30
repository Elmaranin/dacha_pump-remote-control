#pragma once
//
// Receiver board: Waveshare RP2350-Zero (USB-C, castellated GPIO0..29).
// Pump-side device — talks to the nRF24L01+ over SPI0, switches the pump
// relay, and logs over USB-CDC serial to the PC. No display.
//
// NOTE: these GPIO assignments are a sensible starting point for the bare
// Zero board; adjust to match how you actually wire the radio module.
//

// ---- nRF24L01+ (SPI0) ----------------------------------------------------
// Valid SPI0 pins on RP2350: SCK {2,6,18,22}, TX/MOSI {3,7,19,23},
// RX/MISO {0,4,16,20}. CSN/CE/IRQ can be any free GPIO.
#define NRF_SPI_PORT    spi0
#define NRF_SPI_BAUD    (8 * 1000 * 1000)   // 8 MHz; nRF24 tops out at 10 MHz
#define NRF_PIN_SCK     6
#define NRF_PIN_MOSI    7                    // SPI0 TX -> radio MOSI
#define NRF_PIN_MISO    4                    // SPI0 RX <- radio MISO
#define NRF_PIN_CSN     5                    // chip select (driver-managed)
#define NRF_PIN_CE      3                    // RX/TX enable
#define NRF_PIN_IRQ     2                    // active-low data-ready (polled for now)

// ---- pump relay / contactor ----------------------------------------------
// Drives the switch that powers the pump. Active-high here; flip if your
// relay board is active-low.
#define PUMP_RELAY_PIN      8
#define PUMP_RELAY_ACTIVE   1

// ---- on-board addressable RGB LED ---------------------------------------
// RP2350-Zero has a single WS2812 on GPIO16, PIO-driven via status_led.c:
// amber while booting, green when the radio is up and listening, red on fault.
#define RGB_LED_PIN        16
#define WS2812_RGB_ORDER   0    // 0 = GRB (standard WS2812), 1 = RGB

// ---- startup -------------------------------------------------------------
// On reset the USB-CDC port re-enumerates, so a serial monitor needs a moment
// to reconnect. main() waits up to this long for the host to attach before it
// prints/initializes, so boot logs aren't lost. It returns early the instant a
// terminal connects, and still boots headless once the timeout elapses.
// Set to 0 to disable the wait.
#define STARTUP_LOG_WAIT_MS   2000

// ---- radio health check --------------------------------------------------
// While idle (no traffic), re-probe the nRF24 this often and log whether it's
// still accessible (also drives the status LED green/red).
#define NRF24_HEALTHCHECK_PERIOD_MS   20000
