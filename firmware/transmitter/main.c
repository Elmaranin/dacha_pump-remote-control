/*
 * transmitter/main.c — field handheld remote firmware for the Waveshare
 * RP2350-Zero (the same bare board as the receiver). Battery-powered, no screen.
 *
 * Behaviour is the same as the dev-lcd transmitter, minus the display: it
 * periodically polls STATUS, sends PUMP_TOGGLE on a button press, reads the
 * receiver's status from the ack, and derives link state + signal strength from
 * the auto-ack / auto-retransmit count. The UI is two WS2812 LEDs daisy-chained
 * on one data line:
 *
 *   LED0 — link status: solid red = this board's nRF24 not found (not connected);
 *          connected (last packet acked) is a heartbeat whose colour tracks the
 *          pump — green = pump off, blue = pump on; red heartbeat = transmitting
 *          but no ack. The "live" states pulse once per transmit (heartbeat); a
 *          white flash marks a command sent.
 *   LED1 — battery level: green > amber > red, blinking red when critically low.
 *
 * The radio is real: radioTask transmits each command over the nRF24L01+, uses
 * the auto-ack to decide link state, decodes the receiver's status from the ack
 * payload, and derives signal strength from OBSERVE_TX.ARC_CNT. With no module
 * wired LED0 is a solid red (no nRF24); with the module up but no receiver it's a
 * red heartbeat (no-ack).
 */
#include <stdio.h>

#include "pico/stdlib.h"
#include "pico/stdio_usb.h"
#include "hardware/adc.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"

#include "board_config.h"
#include "nrf24_pico_hal.h"
#include "nrf24.h"
#include "prc_protocol.h"
#include "status_led.h"

// The receiver this handheld talks to (its fixed 5-byte address).
static const uint8_t RX_ADDRESS[5] = { 'P', 'R', 'C', 'r', 'x' };

static nrf24_t s_radio;

// ---- command button -------------------------------------------------------
// A single push-button; a press latches a PUMP_TOGGLE for radioTask to send.
static volatile bool       s_send_req = false;
static volatile TickType_t s_cmd_flash_until = 0;  // white-flash window after a send

// ---- shared model published by radioTask, consumed by ledTask -------------
typedef enum { LINK_SENDING = 0, LINK_ACK = 1, LINK_NOACK = 2 } link_state_t;

typedef struct {
	uint8_t link;          // link_state_t
	uint8_t pump;          // prc_pump_state_t; drives LED0 colour (green off / blue on)
	uint8_t signal;        // 0..100 (link quality; logged)
	uint8_t seq;           // increments each tx, drives the heartbeat pulse
	uint8_t radio_present; // 1 = this board's nRF24 answers SPI, 0 = not found
} tx_ui_t;

static QueueHandle_t s_ui_q;   // one-slot mailbox

// ---- status LED levels / battery colours ----------------------------------
#define ST_HI    30u   // heartbeat-high / flash brightness
#define ST_LO    4u    // heartbeat-low brightness
#define ST_SOLID 24u   // steady (no-pulse) red for the no-nRF24 fault

// Map a battery percentage to a (dim) colour. `blink_on` toggles the critical
// state between red and dark so a nearly-empty pack blinks.
static void batt_color(int pct, bool blink_on, uint8_t *r, uint8_t *g, uint8_t *b)
{
	if (pct > 50)        { *r = 0;  *g = 24; *b = 0; }   // green
	else if (pct > 20)   { *r = 24; *g = 12; *b = 0; }   // amber
	else if (pct > 10)   { *r = 28; *g = 0;  *b = 0; }   // red
	else if (blink_on)   { *r = 28; *g = 0;  *b = 0; }   // critical: blink red
	else                 { *r = 0;  *g = 0;  *b = 0; }
}

// Read the pack voltage through the divider and return it in millivolts.
static int battery_read_mv(void)
{
	adc_select_input(BAT_ADC_CHANNEL);
	adc_read();   // discard the first conversion after the mux switch (settling)

	// Oversample: average BAT_OVERSAMPLE reads to knock down ADC/reference noise
	// (random noise falls as 1/sqrt(N)). The 2:1 divider doubles input noise, so
	// this matters — a single read swings a few % on a 1S pack.
	uint32_t acc = 0;
	for (int i = 0; i < BAT_OVERSAMPLE; i++) {
		acc += adc_read();
	}
	uint32_t raw = acc / BAT_OVERSAMPLE;   // averaged 0..4095, 12-bit, 3.3 V ref
	return (int)((float)raw * (3300.0f / 4096.0f) * BAT_DIVIDER);
}

static int battery_pct(int mv)
{
	int pct = (mv - BAT_EMPTY_MV) * 100 / (BAT_FULL_MV - BAT_EMPTY_MV);
	if (pct < 0)   pct = 0;
	if (pct > 100) pct = 100;
	return pct;
}

// ---- button task ----------------------------------------------------------
// Polls the active-low button at 1ms with a ~5ms debounce; a press edge latches
// s_send_req for radioTask.
static void buttonTask(void *arg)
{
	(void)arg;

	gpio_init(BTN_PIN); gpio_set_dir(BTN_PIN, GPIO_IN); gpio_pull_up(BTN_PIN);

	bool pressed = false;   // debounced state
	int  count = 0;         // consecutive opposite-state samples

	for (;;) {
		bool raw = (gpio_get(BTN_PIN) == 0);   // active-low
		if (raw != pressed) {
			if (++count >= 5) {
				pressed = raw;
				count = 0;
				if (pressed) {                 // press edge
					s_send_req = true;
					printf("[tx] button press -> queue TOGGLE\n");
				}
			}
		} else {
			count = 0;
		}
		vTaskDelay(pdMS_TO_TICKS(1));
	}
}

// ---- LED task -------------------------------------------------------------
// Sole owner of the WS2812 chain. Renders LED0 (link/heartbeat/send-flash) and
// LED1 (battery) at ~20 FPS; radioTask only publishes state, never touches the
// strip (so there's no contention on the PIO/latch).
static void ledTask(void *arg)
{
	(void)arg;

	tx_ui_t ui = { .link = LINK_NOACK, .pump = 0, .signal = 0, .seq = 0,
				   .radio_present = 0 };
	int        batt_pct  = 100;
	int        batt_mv   = 0;      // EMA-smoothed pack voltage (0 = not yet sampled)
	TickType_t last_batt = 0;

	for (;;) {
		xQueuePeek(s_ui_q, &ui, 0);   // latest snapshot, non-blocking
		TickType_t now = xTaskGetTickCount();

		// Re-sample the pack voltage every BAT_SAMPLE_MS.
		if (last_batt == 0 || (now - last_batt) >= pdMS_TO_TICKS(BAT_SAMPLE_MS)) {
			last_batt = now;
			int mv = battery_read_mv();
			// Slow EMA on top of the per-sample averaging: the pack voltage moves
			// slowly, so lean on the previous value to kill residual jitter.
			batt_mv = (batt_mv == 0)
			          ? mv
			          : (int)(((batt_mv * (((1 << BAT_EMA_SHIFT) - 1))) + mv) >> BAT_EMA_SHIFT);
			batt_pct = battery_pct(batt_mv);
			printf("[tx] battery: %d mV (%d%%)\n", batt_mv, batt_pct);
		}

		// LED0: link status. The "live" states pulse with the heartbeat; the
		// no-nRF24 fault is steady, so a dead radio (solid red) reads differently
		// from a working radio that just can't reach the receiver (red heartbeat).
		bool    flash = now < s_cmd_flash_until;
		uint8_t v = (ui.seq & 1) ? ST_HI : ST_LO;   // heartbeat level
		uint8_t r, g, b;
		if (flash)                    { r = ST_HI;    g = ST_HI; b = ST_HI; } // white: command sent
		else if (!ui.radio_present)   { r = ST_SOLID; g = 0;     b = 0;     } // solid red: no nRF24
		else if (ui.link == LINK_ACK) {
			// Connected: the heartbeat colour tracks the pump — green when it's
			// off, blue when it's running (pump state comes from the ack payload).
			if (ui.pump == PRC_PUMP_ON) { r = 0; g = 0; b = v; } // blue heartbeat:  connected, pump on
			else                        { r = 0; g = v; b = 0; } // green heartbeat: connected, pump off
		}
		else                          { r = v;        g = 0;     b = 0;     } // red heartbeat: no ack
		status_led_set_pixel(0, r, g, b);

		// LED1: battery level (blinks when critically low).
		bool    blink_on = ((now / pdMS_TO_TICKS(300)) & 1) != 0;
		uint8_t br, bg, bb;
		batt_color(batt_pct, blink_on, &br, &bg, &bb);
		status_led_set_pixel(1, br, bg, bb);

		status_led_show();
		vTaskDelay(pdMS_TO_TICKS(50));
	}
}

// (Re)configure the radio for transmit and report whether it answers SPI. Used
// at boot and to self-heal: a radio that dropped off the bus (e.g. a brownout
// under the no-ack retransmit storm) answers SPI again once it recovers but sits
// in its power-on default state, so it must be re-initialised or it can never ack
// again until a power cycle. Mirrors the receiver's radio_bring_up().
static bool radio_bring_up(void)
{
	nrf24_status_t rc = nrf24_init(&s_radio, nrf24_pico_hal());
	nrf24_set_channel(&s_radio, 76);
	nrf24_open_writing_pipe(&s_radio, RX_ADDRESS);
	return (rc == NRF24_OK) && nrf24_is_present(&s_radio);
}

// ---- radio task -----------------------------------------------------------
static void radioTask(void *arg)
{
	(void)arg;

	nrf24_pico_hal_init_pins();
	bool present = radio_bring_up();
	printf("[tx] nrf24 bring-up: present=%d\n", (int)present);

	tx_ui_t ui = { .link = LINK_SENDING, .pump = PRC_PUMP_OFF, .signal = 0,
				   .seq = 0, .radio_present = (uint8_t)present };
	uint8_t seq = 0;
	bool was_present = present;

	for (;;) {
		// Normally poll STATUS; on a button press, send PUMP_TOGGLE.
		uint8_t command = PRC_CMD_STATUS;
		if (s_send_req) {
			s_send_req = false;
			command = PRC_CMD_PUMP_TOGGLE;
			s_cmd_flash_until = xTaskGetTickCount() + pdMS_TO_TICKS(400);
			printf("[tx] sending TOGGLE (cmd=%u)\n", command);
		}
		prc_command_t cmd = {
			.version = PRC_PROTOCOL_VERSION, .node_id = MY_NODE_ID,
			.command = command, .seq = seq++, .run_seconds = 0,
		};
		uint8_t wire[PRC_COMMAND_WIRE_SIZE];
		prc_command_encode(&cmd, wire);

		ui.link = LINK_SENDING;
		ui.seq  = seq;
		xQueueOverwrite(s_ui_q, &ui);

		// Real transmit. The auto-ack tells us whether the receiver heard us.
		nrf24_status_t wr = nrf24_write(&s_radio, wire, sizeof wire);
		bool got_ack = (wr == NRF24_OK);
		uint8_t arc = nrf24_last_arc(&s_radio);   // retransmits of the last packet
		ui.link = got_ack ? LINK_ACK : LINK_NOACK;

		// Always drain any ack payload(s) the radio received — even on a cycle we
		// reported as failed, a late auto-ack payload can land in the RX FIFO. If
		// left there the 3-slot FIFO fills and wedges the radio (see the
		// anti-lockup flush in nrf24_write); draining every cycle prevents the
		// pile-up and keeps the newest pump status.
		while (nrf24_available(&s_radio)) {
			uint8_t st[PRC_STATUS_WIRE_SIZE];
			if (nrf24_read(&s_radio, st, sizeof st) != NRF24_OK) {
				break;
			}
			prc_status_t status;
			if (prc_status_decode(st, &status)) {
				ui.pump = (uint8_t)status.pump_state;
			}
		}

		if (got_ack) {
			// Fewer retransmits => stronger link (0 retries = 100%).
			ui.signal = (uint8_t)(100u - (arc * 100u) / 15u);
		} else {
			ui.signal = 0;
		}

		// Re-probe presence. If the radio dropped — e.g. a brownout under the
		// no-ack retransmit storm — and has come back, it's sitting in its
		// power-on default state, so re-initialise it. Without this it answers
		// SPI but stays deaf and never acks again until a power cycle — the
		// self-heal the LCD unit never needed because its radio never dropped.
		present = nrf24_is_present(&s_radio);
		if (present && !was_present) {
			printf("[tx] nrf24 reappeared — reconfiguring\n");
			present = radio_bring_up();
		}
		was_present = present;
		ui.radio_present = (uint8_t)present;

		xQueueOverwrite(s_ui_q, &ui);   // ledTask renders from this
		printf("[tx] seq=%u present=%d link=%s pump=%u sig=%u%% arc=%u\n",
			   cmd.seq, (int)present, got_ack ? "ACK" : "NO-ACK",
			   ui.pump, ui.signal, arc);

		vTaskDelay(pdMS_TO_TICKS(850));
	}
}

int main(void)
{
	stdio_init_all();

	// Status LEDs: amber on LED0 while booting; ledTask drives both LEDs once
	// the scheduler is running. Done before any wait so the LED is lit at once.
	status_led_init_count(RGB_LED_PIN, WS2812_RGB_ORDER, STATUS_LED_COUNT);
#if PRC_DEV
	// Dev: also mirror the LED0 status onto the board's on-board WS2812, so a
	// bare dev board shows status without the external chain wired. Prod leaves
	// the on-board LED undriven.
	status_led_init_mirror(ONBOARD_LED_PIN, ONBOARD_LED_RGB_ORDER);
#endif
	status_led_booting();

	// Battery sense on its ADC pin.
	adc_init();
	adc_gpio_init(BAT_ADC_GPIO);

#if PRC_DEBUG
	// Dev + debug ("waited mode"): block until the USB serial monitor attaches,
	// so no boot log is lost. The LED stays amber (booting) meanwhile.
	while (!stdio_usb_connected()) {
		sleep_ms(50);
	}
#else
	// Prod / plain dev: optional bounded boot-log wait (STARTUP_LOG_WAIT_MS;
	// 0 = none). Returns early the instant a terminal connects; boots headless
	// after the timeout.
	for (int waited = 0;
		 waited < STARTUP_LOG_WAIT_MS && !stdio_usb_connected();
		 waited += 50) {
		sleep_ms(50);
	}
#endif

	printf("\n=== Pump Remote Control — TRANSMITTER (RP2350-Zero, WS2812) ===\n");
#if PRC_DEV
#  if PRC_DEBUG
	printf("[tx] build: DEV+DEBUG (on-board LED mirror, waited serial)\n");
#  else
	printf("[tx] build: DEV (on-board LED mirror)\n");
#  endif
#else
	printf("[tx] build: PROD (on-board LED off)\n");
#endif

	s_ui_q = xQueueCreate(1, sizeof(tx_ui_t));

	xTaskCreate(radioTask,  "radio", 1024, NULL, 1, NULL);
	xTaskCreate(buttonTask, "btn",    512, NULL, 3, NULL);
	xTaskCreate(ledTask,    "led",   1024, NULL, 2, NULL);

	vTaskStartScheduler();
	for (;;) { }    // never reached
}
