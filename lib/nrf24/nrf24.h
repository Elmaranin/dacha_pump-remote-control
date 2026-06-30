/*
 * nrf24.h — Platform-agnostic nRF24L01+ driver.
 *
 * This driver contains NO Pico SDK / CMSIS / HAL code. The firmware supplies SPI,
 * GPIO (CE / CSN) and a microsecond delay through the nrf24_hal_t interface,
 * so the exact same object code runs on any MCU (and on a PC for unit tests).
 *
 * Usage sketch:
 *     nrf24_hal_t hal = { .spi_transfer = ..., .set_ce = ..., ... };
 *     nrf24_t radio;
 *     nrf24_init(&radio, &hal);
 *     nrf24_open_writing_pipe(&radio, addr);
 *     nrf24_write(&radio, buf, len);
 */
#ifndef PRC_NRF24_H
#define PRC_NRF24_H

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ */
/* Platform interface — filled in by each firmware project.            */
/* ------------------------------------------------------------------ */

typedef struct {
	/* Full-duplex SPI byte exchange. Sends `len` bytes from `tx`, stores the
	 * simultaneously received bytes into `rx`. Either pointer may be NULL if
	 * that direction is not needed. CSN handling is done by the driver via
	 * set_csn below — do NOT toggle it here. */
	void (*spi_transfer)(const uint8_t *tx, uint8_t *rx, size_t len);

	/* Drive the CE line (RX/TX enable). high = logic 1. */
	void (*set_ce)(bool high);

	/* Drive the CSN / chip-select line. high = deselected. */
	void (*set_csn)(bool high);

	/* Busy-wait for at least `us` microseconds. */
	void (*delay_us)(uint32_t us);

	/* Optional vprintf-style trace sink. When non-NULL the driver narrates each
	 * step (register writes + read-backs, presence probe, power-up). Leave NULL
	 * to keep the driver silent — e.g. for unit tests or release builds. */
	void (*log)(const char *fmt, va_list ap);

	/* Optional opaque pointer passed through for the firmware's own use.
	 * The driver never dereferences it. */
	void *context;
} nrf24_hal_t;

/* ------------------------------------------------------------------ */
/* Driver handle.                                                      */
/* ------------------------------------------------------------------ */

typedef struct {
	const nrf24_hal_t *hal;
	uint8_t address_width; /* in bytes, 3..5 (default 5) */
	uint8_t channel;       /* 0..125 */
	uint8_t payload_size;  /* fixed payload size when not using dynamic */
} nrf24_t;

typedef enum {
	NRF24_OK = 0,
	NRF24_ERR_PARAM,
	NRF24_ERR_NO_HAL,
	NRF24_ERR_TX_FAILED,   /* max retransmits reached */
	NRF24_ERR_RX_EMPTY,
} nrf24_status_t;

#define NRF24_MAX_PAYLOAD 32u

/* ------------------------------------------------------------------ */
/* API — implemented in nrf24.c (stubs for now).                       */
/* ------------------------------------------------------------------ */

/* Bind the driver to a HAL and bring the radio to a known idle state. */
nrf24_status_t nrf24_init(nrf24_t *dev, const nrf24_hal_t *hal);

/* Returns true if a real nRF24L01+ answered (sanity check before use). */
bool nrf24_is_present(nrf24_t *dev);

void nrf24_set_channel(nrf24_t *dev, uint8_t channel);

/* TX side. */
nrf24_status_t nrf24_open_writing_pipe(nrf24_t *dev, const uint8_t *address);
nrf24_status_t nrf24_write(nrf24_t *dev, const void *buf, uint8_t len);

/* Retransmit count (0..15) for the most recent nrf24_write — a proxy for link
 * quality (0 = got through first try, 15 = barely made it). */
uint8_t nrf24_last_arc(nrf24_t *dev);

/* RX side. pipe 0..5. */
nrf24_status_t nrf24_open_reading_pipe(nrf24_t *dev, uint8_t pipe, const uint8_t *address);
void nrf24_start_listening(nrf24_t *dev);
void nrf24_stop_listening(nrf24_t *dev);
bool nrf24_available(nrf24_t *dev);
nrf24_status_t nrf24_read(nrf24_t *dev, void *buf, uint8_t len);

/* Preload up to 32 bytes to be returned in the auto-ack of the next packet
 * received on `pipe` (requires the ack-payload feature, enabled in init). The
 * payload rides the ack of the *next* inbound packet, not the current one. */
nrf24_status_t nrf24_write_ack_payload(nrf24_t *dev, uint8_t pipe, const void *buf, uint8_t len);

/* Power management. */
void nrf24_power_up(nrf24_t *dev);
void nrf24_power_down(nrf24_t *dev);

#ifdef __cplusplus
}
#endif

#endif /* PRC_NRF24_H */
