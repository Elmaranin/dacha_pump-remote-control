#pragma once
//
// Transmitter board: Waveshare RP2350-LCD-1.47-A (handheld remote).
//
//   LCD : ST7789V3, 172 x 320, RGB565, SPI0   (pins from the board schematic)
//   nRF24L01+ : SPI1, reusing the board's unused micro-SD header pins
//
// The handheld sends ON/OFF/STATUS to the receiver and shows the link state
// and signal strength on the LCD.
//

// ---- LCD (SPI0) ----------------------------------------------------------
#define LCD_SPI_PORT    spi0
#define LCD_PIN_DC      16
#define LCD_PIN_CS      17
#define LCD_PIN_CLK     18      // SPI0 SCK
#define LCD_PIN_DIN     19      // SPI0 TX (MOSI)
#define LCD_PIN_RST     20
#define LCD_PIN_BL      21
#define LCD_SPI_BAUD    (40 * 1000 * 1000)   // 40 MHz; drop if you see artifacts

// Panel geometry. The ST7789V3 GRAM is 240x320; the 172-wide glass is
// centred, so column data starts at offset (240-172)/2 = 34.
#define LCD_WIDTH       172
#define LCD_HEIGHT      320
#define LCD_X_OFFSET    34
#define LCD_Y_OFFSET    0

// ---- nRF24L01+ (SPI1) ----------------------------------------------------
// On the exposed right-side header (GP10-15 are NOT broken out on this board).
// SPI1 alt-functions used here: SCK=GP26, TX/MOSI=GP27, RX/MISO=GP28.
// CSN/CE/IRQ are plain GPIOs. Power the module from 3V3 + GND on the left rail.
#define NRF_SPI_PORT    spi1
#define NRF_SPI_BAUD    (8 * 1000 * 1000)   // 8 MHz; nRF24 tops out at 10 MHz
#define NRF_PIN_SCK     26                   // SPI1 SCK
#define NRF_PIN_MOSI    27                   // SPI1 TX -> radio MOSI
#define NRF_PIN_MISO    28                   // SPI1 RX <- radio MISO
#define NRF_PIN_CSN     25                   // chip select (driver-managed)
#define NRF_PIN_CE      9                    // RX/TX enable
#define NRF_PIN_IRQ     8                    // active-low data-ready (polled for now)

// ---- rotary encoder (left-side header GP0..GP5) --------------------------
// Quadrature A/B + push-button, all active-low with internal pull-ups. Rotate
// to pick the command, press to send it. Wire the encoder's + to 3V3, GND to
// GND. (The on-board BOOT button is the QSPI flash CS and can't be read at
// runtime on this dual-core SMP build, so we use a real encoder instead.)
#define ENC_PIN_A    2    // CLK / A
#define ENC_PIN_B    3    // DT  / B
#define ENC_PIN_SW   4    // push button (SW)
// Quadrature transitions per physical detent (KY-040-style is 4; set 1 or 2 if
// your encoder steps multiple menu items per click).
#define ENC_STEPS_PER_DETENT  4

// ---- on-board addressable RGB LED ---------------------------------------
#define RGB_LED_PIN        22   // addressable LED, PIO-driven via status_led.c
#define WS2812_RGB_ORDER   1    // this board's LED is RGB-ordered (R/G swapped)

// ---- startup -------------------------------------------------------------
// On reset the USB-CDC port re-enumerates, so a serial monitor needs a moment
// to reconnect. main() waits up to this long for the host to attach before it
// prints/initializes, so boot logs aren't lost. It returns early the instant a
// terminal connects, and still boots headless once the timeout elapses.
// Set to 0 to disable the wait.
#define STARTUP_LOG_WAIT_MS   2000
