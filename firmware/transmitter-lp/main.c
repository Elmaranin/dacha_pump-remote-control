/*
 * transmitter-lp/main.c — low-power field transmitter (RP2350-Zero).
 *
 * Two run modes, chosen at boot by whether USB is connected:
 *
 *  BENCH  (USB plugged in at cold boot): stay awake — flashable over USB, serial
 *         logs, button handled by a FreeRTOS ISR. This is the dev workflow.
 *
 *  FIELD  (no USB): a COLD power-up (battery just connected) blinks the battery
 *         level (green/blue/red x LP_BATT_BLINKS) and goes straight to DORMANT
 *         deep-sleep (switched core powered off, ~1.15 mA) with the AON timer
 *         (LPOSC) + button as wake sources. Waking POWERS THE CORE BACK ON,
 *         which REBOOTS the chip — each cycle is a fresh boot that sends one
 *         packet and blinks the ack result. Why we woke (timer vs button) is
 *         read back from powman's latched wake status, so even a quick tap
 *         reliably sends a TOGGLE.
 *
 * Serial logging is dev-only: build with LP_DEV=0 for a prod image with no UART.
 */
#include <stdio.h>

#include "pico/stdlib.h"
#include "pico/stdio_usb.h"
#include "hardware/adc.h"
#include "hardware/gpio.h"
#include "hardware/clocks.h"
#include "hardware/powman.h"
#include "hardware/structs/powman.h"
#include "FreeRTOS.h"
#include "task.h"

#include "board_config.h"
#include "nrf24_pico_hal.h"
#include "nrf24.h"
#include "prc_protocol.h"
#include "status_led.h"

// Serial logs are dev-only. Prod build (LP_DEV=0 in CMake) compiles them out.
#if PRC_LP_DEV
#  define LP_LOG(...) printf(__VA_ARGS__)
#else
#  define LP_LOG(...) ((void)0)
#endif

// powman PWRUPn.STATUS (bit 9): latched gpio-wakeup edge; survives the reboot.
#define POWMAN_PWRUP_STATUS_BIT (1u << 9)

static const uint8_t RX_ADDRESS[5] = { 'P', 'R', 'C', 'r', 'x' };

static nrf24_t      s_radio;
static TaskHandle_t s_radio_task;
static uint8_t      s_seq = 0;
static bool         s_present = false;
static bool         s_cold_boot = false;   // set in main(), before the AON timer can start

// ---- button (BENCH mode only): GPIO interrupt, hardware-timer debounce --------
static volatile uint64_t s_btn_last_us = 0;
static volatile uint32_t s_btn_presses = 0;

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

// True if the button (powman gpio wakeup instance 0) caused this boot's wake.
// The edge is latched in powman's always-on domain, so a quick tap counts too.
static bool woke_from_button(void)
{
	return (powman_hw->pwrup[0] & POWMAN_PWRUP_STATUS_BIT) != 0;
}

static bool radio_bring_up(void)
{
	nrf24_status_t rc = nrf24_init(&s_radio, nrf24_pico_hal());
	nrf24_set_channel(&s_radio, 76);
	nrf24_open_writing_pipe(&s_radio, RX_ADDRESS);
	return (rc == NRF24_OK) && nrf24_is_present(&s_radio);
}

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

static void blink_ms(uint8_t r, uint8_t g, uint8_t b, uint32_t ms)
{
	status_led_set_pixel(0, r, g, b);
	status_led_show();
	vTaskDelay(pdMS_TO_TICKS(ms));
	status_led_set_pixel(0, 0, 0, 0);
	status_led_show();
}

// Cold-boot battery indication: LP_BATT_BLINKS blinks, colour by charge level
// (green >= BAT_GOOD_PCT, blue >= BAT_LOW_PCT, red below). Linear on voltage.
static void battery_blink(void)
{
	int mv  = battery_read_mv();
	int pct = (mv - BAT_EMPTY_MV) * 100 / (BAT_FULL_MV - BAT_EMPTY_MV);
	uint8_t r = 0, g = 0, b = 0;
	if      (pct >= BAT_GOOD_PCT) g = MAX_LED_LEVEL;
	else if (pct >= BAT_LOW_PCT)  b = MAX_LED_LEVEL;
	else                          r = MAX_LED_LEVEL;
	LP_LOG("[lp] battery %dmV (~%d%%)\n", mv, pct);
	for (int i = 0; i < LP_BATT_BLINKS; i++) {
		if (i > 0) {
			vTaskDelay(pdMS_TO_TICKS(LP_BATT_GAP_MS));   // gap between blinks
		}
		blink_ms(r, g, b, LP_BATT_BLINK_MS);
	}
}

// One send: power the radio up, transmit, read the ack, log + blink the result.
// A button-triggered send holds the LED longer (LP_LED_HOLD_MS) so it's readable.
static void do_one_send(bool toggle)
{
	if (!s_present) {
		s_present = radio_bring_up();   // self-heal
	}
	nrf24_power_up(&s_radio);

	prc_command_t cmd = {
		.version = PRC_PROTOCOL_VERSION, .node_id = MY_NODE_ID,
		.command = toggle ? PRC_CMD_PUMP_TOGGLE : PRC_CMD_STATUS,
		.seq = s_seq++, .run_seconds = 0,
	};
	uint8_t wire[PRC_COMMAND_WIRE_SIZE];
	prc_command_encode(&cmd, wire);

	nrf24_status_t wr = nrf24_write(&s_radio, wire, sizeof wire);
	bool ack = (wr == NRF24_OK);
	uint8_t pump = PRC_PUMP_OFF;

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

	s_present = nrf24_is_present(&s_radio);
	nrf24_power_down(&s_radio);   // ~uA until the next send

	int mv = s_present ? battery_read_mv() : 0;
	LP_LOG("[lp] %s seq=%u present=%d %s pump=%u batt=%dmV\n",
	       toggle ? "TOGGLE" : "STATUS", cmd.seq, (int)s_present,
	       ack ? "ACK" : "NO-ACK", pump, mv);

	uint8_t r = 0, g = 0, b = 0;
	if (!ack)                     r = MAX_LED_LEVEL;   // red
	else if (pump == PRC_PUMP_ON) b = MAX_LED_LEVEL;   // blue
	else                          g = MAX_LED_LEVEL;   // green
	blink_ms(r, g, b, toggle ? LP_LED_HOLD_MS : LP_LED_BLINK_MS);
}

// ---- FIELD mode: DORMANT deep-sleep, wakes (reboots) on timer or button -------
static void enter_dormant(uint32_t interval_ms)
{
	// A still-held button is a PENDING wake — powman won't sleep while one is
	// pending, so we'd bounce into the awake fallback and stay at ~8 mA. Wait for
	// release (bounded, in case of a stuck pin) and debounce before arming it.
	for (int i = 0; i < 500 && gpio_get(BTN_PIN) == 0; i++) {
		sleep_ms(10);   // up to ~5 s
	}
	sleep_ms(LP_BTN_DEBOUNCE_MS);

	// The AON timer must run from the low-power oscillator — the only clock alive
	// while the switched core is off. Set it up once; it survives across sleeps.
	if (!powman_timer_is_running()) {
		powman_timer_set_1khz_tick_source_lposc();
		powman_timer_start();
	}

	// Sleep with everything switchable powered off; wake back to all-on. SRAM
	// retention isn't needed: waking reboots, so nothing in RAM survives anyway.
	powman_power_state on    = powman_get_power_state();
	powman_power_state sleep = on;
	sleep = powman_power_state_with_domain_off(sleep, POWMAN_POWER_DOMAIN_SWITCHED_CORE);
	sleep = powman_power_state_with_domain_off(sleep, POWMAN_POWER_DOMAIN_XIP_CACHE);
	sleep = powman_power_state_with_domain_off(sleep, POWMAN_POWER_DOMAIN_SRAM_BANK0);
	sleep = powman_power_state_with_domain_off(sleep, POWMAN_POWER_DOMAIN_SRAM_BANK1);
	if (!powman_configure_wakeup_state(sleep, on)) {
		return;   // invalid config — don't sleep forever
	}

	powman_disable_all_wakeups();
	powman_enable_alarm_wakeup_at_ms(powman_timer_get_ms() + interval_ms);
	powman_enable_gpio_wakeup(0, BTN_PIN, /*edge*/ true, /*high*/ false); // button (active-low)

	// The deselected nRF24 tri-states MISO, leaving that pad a floating input —
	// the RP2350-E9 latch condition (~120 uA leak). Reboot-on-wake re-enables it.
	gpio_set_input_enabled(NRF_PIN_MISO, false);

	powman_set_power_state(sleep);   // switched core off => never returns; reboots on wake
}

// ---- BENCH mode: stay awake, flashable, serial, button via ISR ----------------
static void bench_loop(void)
{
	gpio_set_irq_enabled_with_callback(BTN_PIN, GPIO_IRQ_EDGE_FALL, true, button_isr);
	for (;;) {
		uint32_t woke_by_button = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(LP_IDLE_POLL_MS));
		do_one_send(woke_by_button != 0);
	}
}

static void radioTask(void *arg)
{
	(void)arg;

	nrf24_pico_hal_init_pins();
	gpio_init(BTN_PIN); gpio_set_dir(BTN_PIN, GPIO_IN); gpio_pull_up(BTN_PIN);

	if (stdio_usb_connected()) {
		LP_LOG("[lp] BENCH mode (USB) — staying awake, flashable\n");
		status_led_booting();   // amber is bench-only; field boots stay dark
		s_present = radio_bring_up();
		bench_loop();   // never returns
	}

	if (s_cold_boot) {
		// FIELD cold boot: blink the battery level, then sleep. No send — the
		// radio stays in its power-on power-down state (~1 uA) until a wake.
		battery_blink();
	} else {
		// FIELD wake: send one packet (TOGGLE if the button woke us).
		s_present = radio_bring_up();
		do_one_send(woke_from_button());
	}
	enter_dormant(LP_IDLE_POLL_MS);   // reboots on wake; only returns on error

	LP_LOG("[lp] dormant setup failed — falling back to awake\n");
	bench_loop();
}

int main(void)
{
	// 48 MHz core first (before any peripheral init) — see the 3a commit.
	set_sys_clock_khz(48000, true);

	s_cold_boot = !powman_timer_is_running();   // AON timer survives dormant, not power loss

	stdio_init_all();
	adc_init();
	adc_gpio_init(BAT_ADC_GPIO);
	status_led_init_count(RGB_LED_PIN, WS2812_RGB_ORDER, STATUS_LED_COUNT);

	// Only a COLD boot waits for USB (flash window + BENCH detect). A warm wake
	// from dormant (timer already running) skips it, so field duty stays tiny.
	if (s_cold_boot) {
		for (int i = 0; i < 30 && !stdio_usb_connected(); i++) {
			sleep_ms(50);   // up to ~1.5 s
		}
	}

	LP_LOG("\n=== Pump Remote Control — TRANSMITTER-LP (RP2350-Zero) ===\n");

	xTaskCreate(radioTask, "radio", 1024, NULL, 1, &s_radio_task);
	vTaskStartScheduler();
	for (;;) { }
}
