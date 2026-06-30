/*
 * receiver/main.c — pump-side firmware for the RP2350-Zero.
 *
 * Listens for prc_command_t over the nRF24L01+, switches the pump relay, and
 * replies with prc_status_t in the radio ack payload. All activity is logged
 * over USB-CDC serial so you can watch it from the PC.
 *
 * The radio is real: it listens on the nRF24L01+, decodes each prc_command_t,
 * actuates the pump, and preloads a prc_status_t into the auto-ack payload.
 * While idle it re-probes the chip every NRF24_HEALTHCHECK_PERIOD_MS and logs
 * whether it's still accessible.
 */
#include <stdio.h>

#include "pico/stdlib.h"
#include "pico/stdio_usb.h"
#include "FreeRTOS.h"
#include "task.h"

#include "board_config.h"
#include "nrf24_pico_hal.h"
#include "nrf24.h"
#include "prc_protocol.h"
#include "status_led.h"

// Fixed address the receiver listens on; every transmitter writes to it.
static const uint8_t RX_ADDRESS[5] = { 'P', 'R', 'C', 'r', 'x' };

static nrf24_t s_radio;

// ---- pump output ----------------------------------------------------------
static prc_pump_state_t s_pump = PRC_PUMP_OFF;

static void pump_apply(prc_pump_state_t state)
{
	s_pump = state;
	const bool on = (state == PRC_PUMP_ON);
	gpio_put(PUMP_RELAY_PIN, on == (PUMP_RELAY_ACTIVE != 0) ? 1 : 0);
}

static const char *pump_state_str(prc_pump_state_t s)
{
	switch (s) {
	case PRC_PUMP_OFF:   return "OFF";
	case PRC_PUMP_ON:    return "ON";
	case PRC_PUMP_FAULT: return "FAULT";
	default:             return "?";
	}
}

// Apply one decoded command and produce the status reply to ack with.
static void handle_command(const prc_command_t *cmd, prc_status_t *reply)
{
	switch ((prc_command_kind_t)cmd->command) {
	case PRC_CMD_PUMP_OFF:    pump_apply(PRC_PUMP_OFF); break;
	case PRC_CMD_PUMP_ON:     pump_apply(PRC_PUMP_ON);  break;
	case PRC_CMD_PUMP_TOGGLE:
		pump_apply(s_pump == PRC_PUMP_ON ? PRC_PUMP_OFF : PRC_PUMP_ON);
		break;
	case PRC_CMD_STATUS:      /* no state change, just report */ break;
	}

	reply->version           = PRC_PROTOCOL_VERSION;
	reply->pump_state        = (uint8_t)s_pump;
	reply->ack_seq           = cmd->seq;
	reply->remaining_seconds = 0;   // TODO: auto-off run timer
}

// Drain and act on whatever the radio has received.
static void service_received(void)
{
	while (nrf24_available(&s_radio)) {
		uint8_t wire[PRC_COMMAND_WIRE_SIZE];
		if (nrf24_read(&s_radio, wire, sizeof wire) != NRF24_OK) {
			break;
		}
		prc_command_t cmd;
		if (!prc_command_decode(wire, &cmd)) {
			printf("[rx] dropped malformed/foreign-version frame\n");
			continue;
		}

		prc_status_t reply;
		handle_command(&cmd, &reply);

		// Preload the status reply; it rides the auto-ack of the *next* packet.
		uint8_t st[PRC_STATUS_WIRE_SIZE];
		if (prc_status_encode(&reply, st)) {
			nrf24_write_ack_payload(&s_radio, 1, st, sizeof st);
		}
		printf("[rx] node %u cmd=%u seq=%u -> pump=%s  (ack: state=%s seq=%u)\n",
			   cmd.node_id, cmd.command, cmd.seq,
			   pump_state_str(s_pump),
			   pump_state_str((prc_pump_state_t)reply.pump_state),
			   reply.ack_seq);
	}
}

// Configure the radio for our protocol and start listening. Used at boot and
// again after a hot-swapped module reappears (a freshly powered chip answers
// SPI but is in its default state, so it must be re-initialized to actually
// receive). Returns true if the chip is present and configured.
static bool radio_bring_up(void)
{
	nrf24_status_t rc = nrf24_init(&s_radio, nrf24_pico_hal());
	bool present = nrf24_is_present(&s_radio);
	if (rc != NRF24_OK || !present) {
		return false;
	}
	nrf24_open_reading_pipe(&s_radio, 1, RX_ADDRESS);
	nrf24_start_listening(&s_radio);
	return true;
}

static void radioTask(void *arg)
{
	(void)arg;

	nrf24_pico_hal_init_pins();
	bool present = radio_bring_up();
	printf("[rx] nrf24 bring-up: present=%d\n", (int)present);
	if (present) {
		status_led_ok();   // green: radio up, listening, waiting for a transmitter
		printf("[rx] listening on %.5s, pump=%s\n", RX_ADDRESS, pump_state_str(s_pump));
	} else {
		status_led_error();
		printf("[rx] WARNING: no nRF24 answered SPI — check wiring/power "
			   "(SCK=%d MOSI=%d MISO=%d CSN=%d CE=%d).\n",
			   NRF_PIN_SCK, NRF_PIN_MOSI, NRF_PIN_MISO, NRF_PIN_CSN, NRF_PIN_CE);
	}

	// Wait for radio traffic; every NRF24_HEALTHCHECK_PERIOD_MS, re-probe the
	// chip. If a module was hot-swapped in (present now, absent last time),
	// re-initialize it so it actually listens — otherwise it answers SPI but
	// stays deaf, and transmitters never get an ack.
	bool was_present = present;
	TickType_t last_check = xTaskGetTickCount();
	for (;;) {
		service_received();

		TickType_t now = xTaskGetTickCount();
		if ((now - last_check) >= pdMS_TO_TICKS(NRF24_HEALTHCHECK_PERIOD_MS)) {
			last_check = now;
			bool ok = nrf24_is_present(&s_radio);
			if (ok && !was_present) {
				printf("[rx] nrf24 reappeared — reconfiguring\n");
				ok = radio_bring_up();
			}
			was_present = ok;
			printf("[rx] health: nrf24 %s\n", ok ? "accessible" : "LOST");
			if (ok) {
				status_led_ok();
			} else {
				status_led_error();
			}
		}

		vTaskDelay(pdMS_TO_TICKS(10));   // poll cadence for inbound packets
	}
}

int main(void)
{
	stdio_init_all();

	// Status LED: amber from the very first instant of boot; radioTask later
	// sets green/red. Done before the wait loop so the LED is lit immediately,
	// not dark while we wait for the serial monitor.
	status_led_init(RGB_LED_PIN, WS2812_RGB_ORDER);
	status_led_booting();

	// Wait (up to STARTUP_LOG_WAIT_MS) for the USB serial monitor to (re)attach
	// after a reset, so the boot log survives USB re-enumeration. Returns early
	// the moment a terminal connects; still boots headless after the timeout.
	for (int waited = 0;
		 waited < STARTUP_LOG_WAIT_MS && !stdio_usb_connected();
		 waited += 50) {
		sleep_ms(50);
	}

	gpio_init(PUMP_RELAY_PIN);
	gpio_set_dir(PUMP_RELAY_PIN, GPIO_OUT);
	pump_apply(PRC_PUMP_OFF);

	printf("\n=== Pump Remote Control — RECEIVER (RP2350-Zero) ===\n");

	xTaskCreate(radioTask, "radio", 1024, NULL, 2, NULL);

	vTaskStartScheduler();
	for (;;) { }    // never reached
}
