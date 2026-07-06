/*
 * transmitter-lp/main.c — low-power field transmitter (RP2350-Zero).
 *
 * A battery-life-first rewrite of firmware/transmitter. Same radio, same pins,
 * same on-air protocol — but structured so the MCU can sleep almost all the time:
 *
 *   - SINGLE task, event-driven. It blocks on a task notification with a long
 *     timeout: the timeout fires a periodic STATUS poll; a button press (GPIO
 *     interrupt) notifies it to send PUMP_TOGGLE immediately. Between events the
 *     task is blocked, so with tickless idle the core suppresses the tick and
 *     sleeps (see FreeRTOSConfig.h — single-core + configUSE_TICKLESS_IDLE).
 *   - The on-board LED blinks only briefly per send, then goes dark.
 *
 * Staged work (see README):
 *   Stage 1 (this file): event-driven structure + tickless idle (WFI-class sleep).
 *   Stage 2: power the radio down between sends (nrf24_power_down/up).
 *   Stage 3: deeper RP2350 SLEEP/DORMANT via a custom portSUPPRESS_TICKS_AND_SLEEP
 *            + AON/powman timer for the big win.
 */
#include <stdio.h>

#include "pico/stdlib.h"
#include "pico/stdio_usb.h"
#include "hardware/adc.h"
#include "hardware/gpio.h"
#include "hardware/clocks.h"
#include "FreeRTOS.h"
#include "task.h"

#include "board_config.h"
#include "nrf24_pico_hal.h"
#include "nrf24.h"
#include "prc_protocol.h"
#include "status_led.h"

static const uint8_t RX_ADDRESS[5] = { 'P', 'R', 'C', 'r', 'x' };

static nrf24_t      s_radio;
static TaskHandle_t s_radio_task;

// ---- button: GPIO interrupt, debounced -----------------------------------
// Active-low press. The ISR wakes the radio task to send TOGGLE immediately.
// Debounce on the HARDWARE timer (time_us_64), not the FreeRTOS tick: tickless
// idle can freeze the tick during sleep, which makes tick-based timing wrong
// inside an ISR that fires straight out of sleep.
static volatile uint64_t s_btn_last_us = 0;
static volatile uint32_t s_btn_presses = 0;   // accepted presses (shown in the log)

static void button_isr(uint gpio, uint32_t events)
{
	(void)gpio; (void)events;
	uint64_t now = time_us_64();
	if (now - s_btn_last_us < (uint64_t)LP_BTN_DEBOUNCE_MS * 1000u) {
		return;
	}
	s_btn_last_us = now;
	s_btn_presses++;

	BaseType_t hp = pdFALSE;
	vTaskNotifyGiveFromISR(s_radio_task, &hp);
	portYIELD_FROM_ISR(hp);
}

// ---- radio bring-up (also used to self-heal) ------------------------------
static bool radio_bring_up(void)
{
	nrf24_status_t rc = nrf24_init(&s_radio, nrf24_pico_hal());
	nrf24_set_channel(&s_radio, 76);
	nrf24_open_writing_pipe(&s_radio, RX_ADDRESS);
	return (rc == NRF24_OK) && nrf24_is_present(&s_radio);
}

// ---- battery (oversampled) ------------------------------------------------
static int battery_read_mv(void)
{
	adc_select_input(BAT_ADC_CHANNEL);
	adc_read();   // discard first conversion after the mux switch
	uint32_t acc = 0;
	for (int i = 0; i < BAT_OVERSAMPLE; i++) {
		acc += adc_read();
	}
	uint32_t raw = acc / BAT_OVERSAMPLE;
	return (int)((float)raw * (3300.0f / 4096.0f) * BAT_DIVIDER);
}

// ---- brief on-board LED blink (green = ack, red = no-ack) ------------------
static void blink(uint8_t r, uint8_t g, uint8_t b)
{
	status_led_set_pixel(0, r, g, b);
	status_led_show();
	vTaskDelay(pdMS_TO_TICKS(LP_LED_BLINK_MS));
	status_led_set_pixel(0, 0, 0, 0);
	status_led_show();
}

// ---- the one task ---------------------------------------------------------
static void radioTask(void *arg)
{
	(void)arg;

	nrf24_pico_hal_init_pins();
	bool present = radio_bring_up();
	printf("[lp] nrf24 bring-up: present=%d\n", (int)present);

	// Button as an interrupt (no polling task).
	gpio_init(BTN_PIN);
	gpio_set_dir(BTN_PIN, GPIO_IN);
	gpio_pull_up(BTN_PIN);
	gpio_set_irq_enabled_with_callback(BTN_PIN, GPIO_IRQ_EDGE_FALL, true, button_isr);

	uint8_t seq = 0;
	for (;;) {
		// Sleep here until the idle interval elapses OR the button fires. This is
		// the block that tickless idle turns into real sleep.
		uint32_t woke_by_button = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(LP_IDLE_POLL_MS));

		uint8_t command = woke_by_button ? PRC_CMD_PUMP_TOGGLE : PRC_CMD_STATUS;

		// Wake the radio from power-down (it idles at ~uA between sends).
		// radio_bring_up() also powers it up, so power_up is a no-op after a heal.
		if (!present) {
			present = radio_bring_up();   // self-heal if the chip dropped
		}
		nrf24_power_up(&s_radio);

		prc_command_t cmd = {
			.version = PRC_PROTOCOL_VERSION, .node_id = MY_NODE_ID,
			.command = command, .seq = seq++, .run_seconds = 0,
		};
		uint8_t wire[PRC_COMMAND_WIRE_SIZE];
		prc_command_encode(&cmd, wire);

		nrf24_status_t wr = nrf24_write(&s_radio, wire, sizeof wire);
		bool ack = (wr == NRF24_OK);
		uint8_t pump = PRC_PUMP_OFF;

		// Drain any ack payload(s) (keeps the RX FIFO from wedging — see nrf24.c).
		while (nrf24_available(&s_radio)) {
			uint8_t st[PRC_STATUS_WIRE_SIZE];
			if (nrf24_read(&s_radio, st, sizeof st) != NRF24_OK) {
				break;
			}
			prc_status_t status;
			if (prc_status_decode(st, &status)) {
				pump = (uint8_t)status.pump_state;
			}
		}

		present = nrf24_is_present(&s_radio);
		nrf24_power_down(&s_radio);   // ~uA until the next send

		int mv = present ? battery_read_mv() : 0;
		printf("[lp] %s seq=%u present=%d %s pump=%u batt=%dmV btn=%u\n",
			   woke_by_button ? "TOGGLE" : "STATUS", cmd.seq, (int)present,
			   ack ? "ACK" : "NO-ACK", pump, mv, s_btn_presses);

		// Brief status blink, so it can be diagnosed on battery with no serial:
		//   red   = no ack (link down)
		//   green = ack + pump OFF
		//   blue  = ack + pump ON
		// A button press that flips green<->blue confirms the toggle round-tripped.
		uint8_t lr = 0, lg = 0, lb = 0;
		if (!ack)                     lr = 24;   // red
		else if (pump == PRC_PUMP_ON) lb = 24;   // blue
		else                          lg = 24;   // green
		blink(lr, lg, lb);
	}
}

int main(void)
{
	// Run the core at 48 MHz instead of 150 MHz — a pump remote is idle almost
	// always, and dynamic power scales with frequency. Done first, before any
	// peripheral init, so the PIO (WS2812) and SPI dividers derive from the low
	// clock. USB runs from its own 48 MHz PLL, so USB-CDC is unaffected.
	// Must match configCPU_CLOCK_HZ in FreeRTOSConfig.h (48000000).
	set_sys_clock_khz(48000, true);

	stdio_init_all();

	adc_init();
	adc_gpio_init(BAT_ADC_GPIO);

	status_led_init_count(RGB_LED_PIN, WS2812_RGB_ORDER, STATUS_LED_COUNT);
	status_led_booting();

	printf("\n=== Pump Remote Control — TRANSMITTER-LP (RP2350-Zero) ===\n");

	xTaskCreate(radioTask, "radio", 1024, NULL, 1, &s_radio_task);

	vTaskStartScheduler();
	for (;;) { }
}
