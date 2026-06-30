/*
 * transmitter/main.c — handheld remote firmware for the Waveshare
 * RP2350-LCD-1.47-A.
 *
 * Periodically sends a command to the receiver over the nRF24L01+ and shows,
 * on the ST7789 LCD:
 *   - the link / transmit status (sending / ack / no-ack), as a colour band,
 *   - the pump state reported in the ack ("On" / "OFF" / "Err"),
 *   - the link signal strength, as a 5-bar icon + a percentage.
 *
 * The radio is real: radioTask transmits each command over the nRF24L01+,
 * uses the auto-ack to decide link state (sending/ack/no-ack), decodes the
 * receiver's status from the ack payload, and derives signal strength from the
 * auto-retransmit count (OBSERVE_TX.ARC_CNT). With no module wired it simply
 * shows no-ack / 0%.
 */
#include <stdio.h>
#include <string.h>

#include "pico/stdlib.h"
#include "pico/stdio_usb.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"

#include "board_config.h"
#include "st7789.h"
#include "nrf24_pico_hal.h"
#include "nrf24.h"
#include "prc_protocol.h"
#include "status_led.h"

// This handheld's identity and the receiver it talks to.
#define MY_NODE_ID   1
static const uint8_t RX_ADDRESS[5] = { 'P', 'R', 'C', 'r', 'x' };

static nrf24_t s_radio;

// ---- command selector (rotary encoder) ------------------------------------
// Rotate to move through this list; press to send the highlighted command.
typedef struct { uint8_t cmd; const char *label; } tx_cmd_t;
static const tx_cmd_t s_cmds[] = {
	{ PRC_CMD_PUMP_OFF,    "OFF" },
	{ PRC_CMD_PUMP_ON,     "ON" },
	{ PRC_CMD_PUMP_TOGGLE, "TOGGLE" },
};
#define N_CMDS (sizeof s_cmds / sizeof s_cmds[0])

static volatile uint8_t s_sel = 0;        // selected index into s_cmds
static volatile bool    s_send_req = false; // set by the encoder button
static volatile TickType_t s_cmd_flash_until = 0; // blue-flash window after a send

// ---- UI model published by radioTask, consumed by uiTask ------------------
typedef enum { LINK_SENDING = 0, LINK_ACK = 1, LINK_NOACK = 2 } link_state_t;

typedef struct {
	uint8_t link;          // link_state_t
	uint8_t pump;          // prc_pump_state_t
	uint8_t signal;        // 0..100 (link quality)
	uint8_t seq;           // increments each tx, drives the activity blink
	uint8_t radio_present; // 1 = this board's nRF24 answers SPI, 0 = not found
} tx_ui_t;

static QueueHandle_t s_ui_q;   // one-slot mailbox

// ---- shared framebuffer (172*320*2 ~= 110 KB) -----------------------------
static uint16_t s_fb[LCD_WIDTH * LCD_HEIGHT];

static void fb_fill(uint16_t color) {
	for (int i = 0; i < LCD_WIDTH * LCD_HEIGHT; i++) s_fb[i] = color;
}

static void fb_rect(int x, int y, int w, int h, uint16_t color) {
	for (int yy = y; yy < y + h; yy++) {
		if (yy < 0 || yy >= LCD_HEIGHT) continue;
		for (int xx = x; xx < x + w; xx++) {
			if (xx < 0 || xx >= LCD_WIDTH) continue;
			s_fb[yy * LCD_WIDTH + xx] = color;
		}
	}
}

// Filled circle centred at (cx,cy), radius r.
static void fb_circle(int cx, int cy, int r, uint16_t color) {
	for (int yy = cy - r; yy <= cy + r; yy++) {
		if (yy < 0 || yy >= LCD_HEIGHT) continue;
		for (int xx = cx - r; xx <= cx + r; xx++) {
			if (xx < 0 || xx >= LCD_WIDTH) continue;
			int dx = xx - cx, dy = yy - cy;
			if (dx * dx + dy * dy <= r * r) s_fb[yy * LCD_WIDTH + xx] = color;
		}
	}
}

// ---- 7-segment renderer ---------------------------------------------------
// Each glyph is a 7-bit segment mask: bit0=a(top) 1=b(top-right) 2=c(bot-right)
// 3=d(bottom) 4=e(bot-left) 5=f(top-left) 6=g(middle). Enough for the digits
// plus the few letters we need ("On", "OFF", "Err").
#define SEG_BLANK 0x00
#define SEG_O     0x3F   // identical to digit 0
#define SEG_n     0x54
#define SEG_F     0x71
#define SEG_E     0x79
#define SEG_r     0x50

static uint8_t seg_digit(int d) {
	static const uint8_t m[10] = {
		0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F
	};
	return (d >= 0 && d <= 9) ? m[d] : SEG_BLANK;
}

// Draw one 7-seg cell at (x,y), cell size w*h, stroke thickness t.
static void draw_seg(int x, int y, int w, int h, int t, uint8_t mask, uint16_t col) {
	const int segH = (h - 3 * t) / 2;
	if (mask & 0x01) fb_rect(x + t,     y,                w - 2 * t, t,    col); // a
	if (mask & 0x02) fb_rect(x + w - t, y + t,            t,         segH, col); // b
	if (mask & 0x04) fb_rect(x + w - t, y + 2 * t + segH, t,         segH, col); // c
	if (mask & 0x08) fb_rect(x + t,     y + h - t,        w - 2 * t, t,    col); // d
	if (mask & 0x10) fb_rect(x,         y + 2 * t + segH, t,         segH, col); // e
	if (mask & 0x20) fb_rect(x,         y + t,            t,         segH, col); // f
	if (mask & 0x40) fb_rect(x + t,     y + t + segH,     w - 2 * t, t,    col); // g
}

// Draw a row of segment glyphs; returns the x just past the last cell.
static int draw_seg_str(int x, int y, int w, int h, int t, int gap,
						const uint8_t *masks, int n, uint16_t col) {
	for (int i = 0; i < n; i++) {
		draw_seg(x, y, w, h, t, masks[i], col);
		x += w + gap;
	}
	return x;
}

// ---- tiny 5x7 bitmap font (uppercase subset for the command labels) -------
// Each glyph is 7 rows; the low 5 bits are pixels, bit4 = leftmost. Add glyphs
// here if you add commands with new letters.
static const uint8_t *glyph5x7(char c) {
	static const uint8_t SP[7] = { 0,0,0,0,0,0,0 };
	static const uint8_t O[7]  = { 0x0E,0x11,0x11,0x11,0x11,0x11,0x0E };
	static const uint8_t F[7]  = { 0x1F,0x10,0x10,0x1E,0x10,0x10,0x10 };
	static const uint8_t N[7]  = { 0x11,0x19,0x15,0x13,0x11,0x11,0x11 };
	static const uint8_t T[7]  = { 0x1F,0x04,0x04,0x04,0x04,0x04,0x04 };
	static const uint8_t G[7]  = { 0x0E,0x11,0x10,0x17,0x11,0x11,0x0F };
	static const uint8_t L[7]  = { 0x10,0x10,0x10,0x10,0x10,0x10,0x1F };
	static const uint8_t E[7]  = { 0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F };
	switch (c) {
	case 'O': return O; case 'F': return F; case 'N': return N;
	case 'T': return T; case 'G': return G; case 'L': return L;
	case 'E': return E; default:  return SP;
	}
}

// Pixel width of a string at the given scale (5px glyph + 1px gap).
static int text_width(const char *s, int scale) {
	return (int)strlen(s) * 6 * scale;
}

static void draw_text(int x, int y, int scale, const char *s, uint16_t col) {
	for (; *s; ++s) {
		const uint8_t *g = glyph5x7(*s);
		for (int row = 0; row < 7; row++) {
			for (int cx = 0; cx < 5; cx++) {
				if (g[row] & (1u << (4 - cx))) {
					fb_rect(x + cx * scale, y + row * scale, scale, scale, col);
				}
			}
		}
		x += 6 * scale;   // glyph + 1px spacing
	}
}

// ---- screen regions -------------------------------------------------------

static uint16_t link_color(link_state_t s) {
	switch (s) {
	case LINK_ACK:   return rgb565(0,   180, 70);    // green: pump answered
	case LINK_NOACK: return rgb565(200, 30,  30);    // red:   no reply
	default:         return rgb565(210, 160, 0);     // amber: sending
	}
}

// Top status band, a local-radio presence dot (left) and a TX activity dot (right).
// cmd_flash overrides the band blue briefly right after a command is sent.
static void draw_header(link_state_t link, uint8_t seq, bool radio_present, bool cmd_flash) {
	uint16_t band = cmd_flash ? rgb565(0, 90, 255) : link_color(link);
	fb_rect(0, 0, LCD_WIDTH, 46, band);

	// presence dot (left): green = this board's nRF24 is found, red = not found.
	// White ring keeps it visible on any band colour.
	uint16_t pres = radio_present ? rgb565(0, 230, 0) : rgb565(230, 0, 0);
	fb_circle(21, 23, 10, rgb565(255, 255, 255));
	fb_circle(21, 23, 8, pres);

	// activity dot (right): blinks white/black with each transmit
	uint16_t dot = (seq & 1) ? rgb565(255,255,255) : rgb565(0,0,0);
	fb_circle(LCD_WIDTH - 21, 23, 9, dot);
}

// Big pump-state readout: "On" / "OFF" / "Err", colour-coded.
static void draw_pump_state(prc_pump_state_t pump) {
	const int x = 18, y = 70, w = 40, h = 64, t = 8, gap = 8;
	uint8_t masks[3];
	int n;
	uint16_t col;
	switch (pump) {
	case PRC_PUMP_ON:
		masks[0] = SEG_O; masks[1] = SEG_n; n = 2;
		col = rgb565(0, 220, 90);
		break;
	case PRC_PUMP_FAULT:
		masks[0] = SEG_E; masks[1] = SEG_r; masks[2] = SEG_r; n = 3;
		col = rgb565(255, 60, 60);
		break;
	case PRC_PUMP_OFF:
	default:
		masks[0] = SEG_O; masks[1] = SEG_F; masks[2] = SEG_F; n = 3;
		col = rgb565(120, 120, 120);
		break;
	}
	draw_seg_str(x, y, w, h, t, gap, masks, n, col);
}

// 5-bar phone-style signal icon for 0..100 quality.
static void draw_signal_bars(int x, int y, uint8_t quality) {
	const int bars = 5, bw = 18, gap = 6, baseH = 14, step = 14;
	int lit = (quality * bars + 99) / 100;   // 0..5, rounding up
	if (lit > bars) lit = bars;
	uint16_t on = quality >= 60 ? rgb565(0,200,90)
				: quality >= 30 ? rgb565(220,170,0)
								: rgb565(220,40,40);
	for (int i = 0; i < bars; i++) {
		int h = baseH + i * step;
		int bx = x + i * (bw + gap);
		int by = y - h;
		fb_rect(bx, by, bw, h, (i < lit) ? on : rgb565(40,40,40));
	}
}

// Signal percentage as two 7-seg digits.
static void draw_signal_pct(int x, int y, uint8_t quality) {
	const int w = 32, h = 52, t = 7, gap = 7;
	if (quality > 99) quality = 99;
	uint8_t masks[2] = { seg_digit(quality / 10), seg_digit(quality % 10) };
	int xe = draw_seg_str(x, y, w, h, t, gap, masks, 2, rgb565(230,230,230));
	// a small "%" mark: two dots and a slash, drawn with rects
	int px = xe + 6;
	fb_rect(px,      y + 4,  8, 8, rgb565(230,230,230));
	fb_rect(px + 16, y + 32, 8, 8, rgb565(230,230,230));
	for (int i = 0; i < 6; i++)
		fb_rect(px + 18 - i * 3, y + 4 + i * 7, 4, 4, rgb565(230,230,230));
}

// Command selector: the command the encoder button will send. Small panel with
// the highlighted label, sitting just under the big status readout.
static void draw_command_selector(uint8_t idx, int y) {
	const int scale = 3, gh = 7 * scale;   // glyph height
	// panel background so it reads as a selectable control
	fb_rect(8, y - 6, LCD_WIDTH - 16, gh + 12, rgb565(20, 24, 40));
	const char *label = s_cmds[idx].label;
	int x = (LCD_WIDTH - text_width(label, scale)) / 2;
	draw_text(x, y, scale, label, rgb565(0, 200, 255));   // cyan
}

// ---- render task ----------------------------------------------------------
static void uiTask(void *arg) {
	(void)arg;
	st7789_init();

	tx_ui_t ui = { .link = LINK_SENDING, .pump = PRC_PUMP_OFF, .signal = 0, .seq = 0 };

	for (;;) {
		xQueuePeek(s_ui_q, &ui, 0);   // latest snapshot, non-blocking

		fb_fill(rgb565(0, 0, 0));
		bool cmd_flash = xTaskGetTickCount() < s_cmd_flash_until;
		draw_header((link_state_t)ui.link, ui.seq, ui.radio_present != 0, cmd_flash);
		draw_pump_state((prc_pump_state_t)ui.pump);   // receiver's reported state

		// command selector (encoder) just under the status readout
		draw_command_selector(s_sel, 150);

		// link strength moved to the very bottom
		draw_signal_pct(20, 188, ui.signal);   // percentage
		draw_signal_bars(16, 315, ui.signal);  // bars along the bottom edge

		st7789_blit(s_fb);
		vTaskDelay(pdMS_TO_TICKS(33));   // ~30 FPS
	}
}

// ---- encoder task ---------------------------------------------------------
// Polls the quadrature encoder + button at 1ms. Rotation moves s_sel through
// the command list; a button press latches s_send_req for radioTask.
static void encoderTask(void *arg) {
	(void)arg;

	gpio_init(ENC_PIN_A);  gpio_set_dir(ENC_PIN_A,  GPIO_IN); gpio_pull_up(ENC_PIN_A);
	gpio_init(ENC_PIN_B);  gpio_set_dir(ENC_PIN_B,  GPIO_IN); gpio_pull_up(ENC_PIN_B);
	gpio_init(ENC_PIN_SW); gpio_set_dir(ENC_PIN_SW, GPIO_IN); gpio_pull_up(ENC_PIN_SW);

	// Quadrature transition table: index = (prev<<2)|cur, value = direction.
	static const int8_t qtbl[16] = { 0,-1, 1, 0,  1, 0, 0,-1,
									-1, 0, 0, 1,  0, 1,-1, 0 };
	uint8_t prev = (uint8_t)((gpio_get(ENC_PIN_A) << 1) | gpio_get(ENC_PIN_B));
	int accum = 0;

	bool sw_pressed = false;   // debounced state
	int  sw_count = 0;         // consecutive opposite-state samples

	for (;;) {
		// --- rotation ---
		uint8_t cur = (uint8_t)((gpio_get(ENC_PIN_A) << 1) | gpio_get(ENC_PIN_B));
		accum += qtbl[((prev << 2) | cur) & 0x0F];
		prev = cur;
		if (accum >= ENC_STEPS_PER_DETENT) {
			accum -= ENC_STEPS_PER_DETENT;
			s_sel = (uint8_t)((s_sel + 1) % N_CMDS);
		} else if (accum <= -ENC_STEPS_PER_DETENT) {
			accum += ENC_STEPS_PER_DETENT;
			s_sel = (uint8_t)((s_sel + N_CMDS - 1) % N_CMDS);
		}

		// --- button (active-low), ~5ms debounce ---
		bool raw = (gpio_get(ENC_PIN_SW) == 0);
		if (raw != sw_pressed) {
			if (++sw_count >= 5) {
				sw_pressed = raw;
				sw_count = 0;
				if (sw_pressed) {           // press edge
					s_send_req = true;
					printf("[tx] encoder press -> queue %s\n", s_cmds[s_sel].label);
				}
			}
		} else {
			sw_count = 0;
		}

		vTaskDelay(pdMS_TO_TICKS(1));
	}
}

// WS2812 status: colour = link, brightness pulse = heartbeat (one beat per TX).
//   blue  = this board's radio not found
//   green = connected (last packet was acked by the receiver)
//   red   = transmitting but no ack (receiver down / out of range)
// Meant to fully replace the LCD once the display board is removed.
static void update_status_led(bool present, bool got_ack, bool beat) {
	const uint8_t hi = 30, lo = 4;       // pulse high/low brightness
	uint8_t v = beat ? hi : lo;
	if (!present)     status_led_set(0, 0, v);   // blue
	else if (got_ack) status_led_set(0, v, 0);   // green
	else              status_led_set(v, 0, 0);   // red
}

// ---- radio task -----------------------------------------------------------
static void radioTask(void *arg) {
	(void)arg;

	nrf24_pico_hal_init_pins();
	nrf24_status_t rc = nrf24_init(&s_radio, nrf24_pico_hal());
	nrf24_set_channel(&s_radio, 76);
	nrf24_open_writing_pipe(&s_radio, RX_ADDRESS);

	bool present = nrf24_is_present(&s_radio);
	printf("[tx] nrf24_init -> %d, present=%d\n", rc, (int)present);

	tx_ui_t ui = { .link = LINK_SENDING, .pump = PRC_PUMP_OFF, .signal = 0,
				   .seq = 0, .radio_present = (uint8_t)present };
	uint8_t seq = 0;

	for (;;) {
		// Normally poll STATUS; on an encoder press, send the chosen command.
		uint8_t command = PRC_CMD_STATUS;
		if (s_send_req) {
			s_send_req = false;
			command = s_cmds[s_sel].cmd;
			s_cmd_flash_until = xTaskGetTickCount() + pdMS_TO_TICKS(400);
			printf("[tx] sending %s (cmd=%u)\n", s_cmds[s_sel].label, command);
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

		if (got_ack) {
			// If the receiver attached a status ack payload, decode the pump state.
			if (nrf24_available(&s_radio)) {
				uint8_t st[PRC_STATUS_WIRE_SIZE];
				if (nrf24_read(&s_radio, st, sizeof st) == NRF24_OK) {
					prc_status_t status;
					if (prc_status_decode(st, &status)) {
						ui.pump = (uint8_t)status.pump_state;
					}
				}
			}
			// Fewer retransmits => stronger link (0 retries = 100%).
			ui.signal = (uint8_t)(100u - (arc * 100u) / 15u);
		} else {
			ui.signal = 0;
		}

		// present : is THIS board's radio answering SPI (re-checked each cycle).
		// arc=15 on NO-ACK => our radio works but nobody acked (receiver down).
		// arc=0  on NO-ACK with present=0 => our own radio isn't there.
		present = nrf24_is_present(&s_radio);
		ui.radio_present = (uint8_t)present;

		xQueueOverwrite(s_ui_q, &ui);
		if (xTaskGetTickCount() < s_cmd_flash_until) {
			status_led_set(0, 0, 40);   // blue: a command was just sent
		} else {
			update_status_led(present, got_ack, (seq & 1) != 0);
		}
		printf("[tx] seq=%u present=%d link=%s pump=%u sig=%u%% arc=%u\n",
			   cmd.seq, (int)present, got_ack ? "ACK" : "NO-ACK",
			   ui.pump, ui.signal, arc);

		vTaskDelay(pdMS_TO_TICKS(850));
	}
}

int main(void) {
	stdio_init_all();

	// Status LED: amber while booting; radioTask drives link colour + heartbeat.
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

	printf("\n=== Pump Remote Control — TRANSMITTER (RP2350-LCD-1.47-A) ===\n");

	s_ui_q = xQueueCreate(1, sizeof(tx_ui_t));

	xTaskCreate(uiTask,    "ui",    2048, NULL, 2, NULL);
	xTaskCreate(radioTask, "radio", 1024, NULL, 1, NULL);
	xTaskCreate(encoderTask, "enc",  512, NULL, 3, NULL);

	vTaskStartScheduler();
	for (;;) { }    // never reached
}
