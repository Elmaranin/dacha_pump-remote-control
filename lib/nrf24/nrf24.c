/*
 * nrf24.c — nRF24L01+ driver implementation.
 *
 * Real register sequencing for init + presence check; TX/RX paths are the next
 * milestone (still TODO below). No platform headers are included here on
 * purpose — SPI, GPIO and timing all go through dev->hal, and optional tracing
 * goes through dev->hal->log (a vprintf-style sink the firmware supplies).
 */
#include "nrf24.h"
#include "nrf24_reg.h"

/* ------------------------------------------------------------------ */
/* Optional trace logging (no-op when the HAL supplies no sink).        */
/* ------------------------------------------------------------------ */

#if defined(__GNUC__)
__attribute__((format(printf, 2, 3)))
#endif
static void nrf24_log(nrf24_t *dev, const char *fmt, ...)
{
	if (dev->hal->log == NULL) {
		return;
	}
	va_list ap;
	va_start(ap, fmt);
	dev->hal->log(fmt, ap);
	va_end(ap);
}

/* ------------------------------------------------------------------ */
/* Low-level register access via the injected HAL.                     */
/* ------------------------------------------------------------------ */

static uint8_t nrf24_read_register(nrf24_t *dev, uint8_t reg)
{
	uint8_t tx[2] = { (uint8_t)(NRF24_CMD_R_REGISTER | reg), NRF24_CMD_NOP };
	uint8_t rx[2] = { 0, 0 };

	dev->hal->set_csn(false);
	dev->hal->spi_transfer(tx, rx, sizeof tx);
	dev->hal->set_csn(true);
	return rx[1];
}

static void nrf24_write_register(nrf24_t *dev, uint8_t reg, uint8_t value)
{
	uint8_t tx[2] = { (uint8_t)(NRF24_CMD_W_REGISTER | reg), value };

	dev->hal->set_csn(false);
	dev->hal->spi_transfer(tx, NULL, sizeof tx);
	dev->hal->set_csn(true);
}

/* Single-byte SPI command (e.g. FLUSH_RX/TX); returns the STATUS shifted out. */
static uint8_t nrf24_command(nrf24_t *dev, uint8_t cmd)
{
	uint8_t tx = cmd, rx = 0;

	dev->hal->set_csn(false);
	dev->hal->spi_transfer(&tx, &rx, 1);
	dev->hal->set_csn(true);
	return rx;
}

/* Multi-byte register (e.g. the 5-byte TX_ADDR / RX_ADDR_Px); CSN spans both
 * the command byte and the data so the chip sees one contiguous transaction. */
static void nrf24_write_bytes(nrf24_t *dev, uint8_t reg, const uint8_t *src, uint8_t len)
{
	uint8_t cmd = (uint8_t)(NRF24_CMD_W_REGISTER | reg);

	dev->hal->set_csn(false);
	dev->hal->spi_transfer(&cmd, NULL, 1);
	dev->hal->spi_transfer(src, NULL, len);
	dev->hal->set_csn(true);
}

static void nrf24_read_bytes(nrf24_t *dev, uint8_t reg, uint8_t *dst, uint8_t len)
{
	uint8_t cmd = (uint8_t)(NRF24_CMD_R_REGISTER | reg);

	dev->hal->set_csn(false);
	dev->hal->spi_transfer(&cmd, NULL, 1);
	dev->hal->spi_transfer(NULL, dst, len);
	dev->hal->set_csn(true);
}

/* Write a config register, read it back, and trace the result. Returns true
 * when the read-back matches — i.e. the chip latched what we sent. */
static bool nrf24_write_verify(nrf24_t *dev, uint8_t reg, uint8_t value, const char *name)
{
	nrf24_write_register(dev, reg, value);
	uint8_t got = nrf24_read_register(dev, reg);
	bool ok = (got == value);
	nrf24_log(dev, "[nrf24]   %-9s (0x%02X) <= 0x%02X  read 0x%02X  %s\n",
	          name, reg, value, got, ok ? "ok" : "MISMATCH");
	return ok;
}

/* ------------------------------------------------------------------ */
/* Public API.                                                         */
/* ------------------------------------------------------------------ */

nrf24_status_t nrf24_init(nrf24_t *dev, const nrf24_hal_t *hal)
{
	if (dev == NULL || hal == NULL) {
		return NRF24_ERR_PARAM;
	}
	if (hal->spi_transfer == NULL || hal->set_ce == NULL ||
	    hal->set_csn == NULL || hal->delay_us == NULL) {
		return NRF24_ERR_NO_HAL;
	}

	dev->hal = hal;
	dev->address_width = 5;
	dev->channel = 76;
	dev->payload_size = NRF24_MAX_PAYLOAD;

	nrf24_log(dev, "[nrf24] init: CE=low, CSN=high; waiting 100ms power-on reset\n");
	hal->set_ce(false);
	hal->set_csn(true);
	hal->delay_us(100000); /* Tpor: power-on reset is <=100ms */

	nrf24_log(dev, "[nrf24] configuring registers (write => read-back):\n");
	bool ok = true;
	/* CRC on, 2-byte; powered down for now (we set PWR_UP last), PRIM_RX=0. */
	ok &= nrf24_write_verify(dev, NRF24_REG_CONFIG,
	                         NRF24_CONFIG_EN_CRC | NRF24_CONFIG_CRCO, "CONFIG");
	ok &= nrf24_write_verify(dev, NRF24_REG_EN_AA,      NRF24_PIPE_ALL,  "EN_AA");
	ok &= nrf24_write_verify(dev, NRF24_REG_EN_RXADDR,
	                         NRF24_PIPE0 | NRF24_PIPE1, "EN_RXADDR");
	ok &= nrf24_write_verify(dev, NRF24_REG_SETUP_AW,   NRF24_SETUP_AW_5BYTES, "SETUP_AW");
	ok &= nrf24_write_verify(dev, NRF24_REG_SETUP_RETR, NRF24_SETUP_RETR_1500US_15, "SETUP_RETR");
	ok &= nrf24_write_verify(dev, NRF24_REG_RF_CH,      dev->channel, "RF_CH");
	/* 250 kbps for maximum range (best RX sensitivity). Both ends must match. */
	ok &= nrf24_write_verify(dev, NRF24_REG_RF_SETUP,   NRF24_RF_SETUP_250KBPS_0DBM, "RF_SETUP");
	/* Dynamic payloads + ack payloads (the protocol carries status in the ack). */
	ok &= nrf24_write_verify(dev, NRF24_REG_FEATURE,
	                         NRF24_FEATURE_EN_DPL | NRF24_FEATURE_EN_ACK_PAY, "FEATURE");
	ok &= nrf24_write_verify(dev, NRF24_REG_DYNPD,      NRF24_PIPE_ALL,  "DYNPD");

	/* Clear any latched IRQ flags (write 1 to clear) and empty both FIFOs. */
	nrf24_write_register(dev, NRF24_REG_STATUS,
	                     NRF24_STATUS_RX_DR | NRF24_STATUS_TX_DS | NRF24_STATUS_MAX_RT);
	nrf24_command(dev, NRF24_CMD_FLUSH_RX);
	nrf24_command(dev, NRF24_CMD_FLUSH_TX);
	nrf24_log(dev, "[nrf24]   STATUS flags cleared, RX/TX FIFOs flushed\n");

	/* Power up; stay in Standby-I (CE low). Tpd2stby ~1.5ms. */
	uint8_t cfg = nrf24_read_register(dev, NRF24_REG_CONFIG);
	nrf24_write_register(dev, NRF24_REG_CONFIG, cfg | NRF24_CONFIG_PWR_UP);
	hal->delay_us(2000);
	nrf24_log(dev, "[nrf24] powered up: CONFIG=0x%02X, Standby-I%s\n",
	          nrf24_read_register(dev, NRF24_REG_CONFIG),
	          ok ? "" : "  (WARNING: a register read-back mismatched)");

	return ok ? NRF24_OK : NRF24_ERR_NO_HAL;
}

bool nrf24_is_present(nrf24_t *dev)
{
	/* Write a recognizable 5-byte pattern to TX_ADDR and read it back. A real
	 * nRF24L01+ stores and returns it; a missing/miswired chip returns all
	 * 0x00 or 0xFF. Non-destructive: TX_ADDR is saved and restored, so this is
	 * safe to call after open_writing_pipe or during a live RX/TX session. */
	static const uint8_t probe[5] = { 0xA5, 0x5A, 0xC3, 0x3C, 0x69 };
	uint8_t back[5] = { 0 };
	uint8_t saved[5] = { 0 };

	nrf24_read_bytes(dev, NRF24_REG_TX_ADDR, saved, dev->address_width);
	nrf24_write_bytes(dev, NRF24_REG_TX_ADDR, probe, sizeof probe);
	nrf24_read_bytes(dev, NRF24_REG_TX_ADDR, back, sizeof back);
	nrf24_write_bytes(dev, NRF24_REG_TX_ADDR, saved, dev->address_width);

	bool match = true;
	for (unsigned i = 0; i < sizeof probe; i++) {
		match &= (back[i] == probe[i]);
	}
	nrf24_log(dev,
	          "[nrf24] presence probe TX_ADDR: wrote %02X%02X%02X%02X%02X "
	          "read %02X%02X%02X%02X%02X => %s\n",
	          probe[0], probe[1], probe[2], probe[3], probe[4],
	          back[0], back[1], back[2], back[3], back[4],
	          match ? "PRESENT" : "NOT FOUND");
	return match;
}

void nrf24_set_channel(nrf24_t *dev, uint8_t channel)
{
	dev->channel = channel;
	nrf24_write_register(dev, NRF24_REG_RF_CH, channel);
	nrf24_log(dev, "[nrf24] RF_CH <= %u (%u MHz)\n", channel, 2400u + channel);
}

nrf24_status_t nrf24_open_writing_pipe(nrf24_t *dev, const uint8_t *address)
{
	if (address == NULL) {
		return NRF24_ERR_PARAM;
	}
	/* For Enhanced ShockBurst the TX address and RX pipe 0 must match, so the
	 * radio can receive the auto-ack (and ack payload) back from the target. */
	nrf24_write_bytes(dev, NRF24_REG_TX_ADDR, address, dev->address_width);
	nrf24_write_bytes(dev, NRF24_REG_RX_ADDR_P0, address, dev->address_width);

	uint8_t en = nrf24_read_register(dev, NRF24_REG_EN_RXADDR);
	nrf24_write_register(dev, NRF24_REG_EN_RXADDR, (uint8_t)(en | NRF24_PIPE0));
	nrf24_log(dev, "[nrf24] writing pipe set (TX_ADDR + RX_P0 match target)\n");
	return NRF24_OK;
}

nrf24_status_t nrf24_write(nrf24_t *dev, const void *buf, uint8_t len)
{
	if (buf == NULL || len == 0 || len > NRF24_MAX_PAYLOAD) {
		return NRF24_ERR_PARAM;
	}

	/* Ensure TX mode (PRIM_RX=0), and a clean status. */
	uint8_t cfg = nrf24_read_register(dev, NRF24_REG_CONFIG);
	if (cfg & NRF24_CONFIG_PRIM_RX) {
		nrf24_write_register(dev, NRF24_REG_CONFIG, (uint8_t)(cfg & ~NRF24_CONFIG_PRIM_RX));
	}
	nrf24_write_register(dev, NRF24_REG_STATUS,
	                     NRF24_STATUS_RX_DR | NRF24_STATUS_TX_DS | NRF24_STATUS_MAX_RT);

	/* Anti-lockup: a full RX FIFO — e.g. stray ack payloads left unread by
	 * earlier failed / edge-of-range cycles — stops the radio from receiving any
	 * further auto-acks, so TX_DS never sets and the link is wedged until a power
	 * cycle. Flush it before transmitting so the radio self-heals. */
	if (nrf24_read_register(dev, NRF24_REG_FIFO_STATUS) & NRF24_FIFO_RX_FULL) {
		nrf24_command(dev, NRF24_CMD_FLUSH_RX);
		nrf24_write_register(dev, NRF24_REG_STATUS, NRF24_STATUS_RX_DR);
		nrf24_log(dev, "[nrf24] RX FIFO was full before TX — flushed (anti-lockup)\n");
	}

	/* Load the TX FIFO. */
	uint8_t cmd = NRF24_CMD_W_TX_PAYLOAD;
	dev->hal->set_csn(false);
	dev->hal->spi_transfer(&cmd, NULL, 1);
	dev->hal->spi_transfer((const uint8_t *)buf, NULL, len);
	dev->hal->set_csn(true);

	/* A CE pulse >10us kicks off the transmission. */
	dev->hal->set_ce(true);
	dev->hal->delay_us(15);
	dev->hal->set_ce(false);

	/* Wait for the result: TX_DS (acked) or MAX_RT (gave up). At 250 kbps the
	 * full 15-retry sequence (ARD 1500us + on-air + ack time) can run to ~40ms,
	 * so poll up to ~70ms — otherwise a slow-but-valid ack at the range edge is
	 * mistaken for a failure (and its payload can leak into the RX FIFO). */
	uint8_t status = 0;
	for (int i = 0; i < 700; i++) {
		status = nrf24_command(dev, NRF24_CMD_NOP);
		if (status & (NRF24_STATUS_TX_DS | NRF24_STATUS_MAX_RT)) {
			break;
		}
		dev->hal->delay_us(100);
	}

	if (status & NRF24_STATUS_MAX_RT) {
		nrf24_write_register(dev, NRF24_REG_STATUS, NRF24_STATUS_MAX_RT);
		nrf24_command(dev, NRF24_CMD_FLUSH_TX);
		return NRF24_ERR_TX_FAILED;
	}
	if (!(status & NRF24_STATUS_TX_DS)) {
		/* Neither flag set within the window (no radio, or MAX_RT lands just
		 * after we stop polling): flush TX and clear a possibly-latching MAX_RT
		 * so the next send starts from a clean state. */
		nrf24_write_register(dev, NRF24_REG_STATUS, NRF24_STATUS_MAX_RT);
		nrf24_command(dev, NRF24_CMD_FLUSH_TX);
		return NRF24_ERR_TX_FAILED;
	}

	nrf24_write_register(dev, NRF24_REG_STATUS, NRF24_STATUS_TX_DS);
	return NRF24_OK;
}

uint8_t nrf24_last_arc(nrf24_t *dev)
{
	/* OBSERVE_TX low nibble = retransmits for the most recent packet. */
	return (uint8_t)(nrf24_read_register(dev, NRF24_REG_OBSERVE_TX) & 0x0Fu);
}

nrf24_status_t nrf24_open_reading_pipe(nrf24_t *dev, uint8_t pipe, const uint8_t *address)
{
	if (pipe > 5 || address == NULL) {
		return NRF24_ERR_PARAM;
	}
	/* Pipes 0 and 1 hold a full address; 2..5 share P1's upper bytes and only
	 * store their own least-significant byte. */
	if (pipe == 0) {
		nrf24_write_bytes(dev, NRF24_REG_RX_ADDR_P0, address, dev->address_width);
	} else if (pipe == 1) {
		nrf24_write_bytes(dev, NRF24_REG_RX_ADDR_P1, address, dev->address_width);
	} else {
		nrf24_write_register(dev, (uint8_t)(NRF24_REG_RX_ADDR_P1 + (pipe - 1)), address[0]);
	}

	uint8_t en = nrf24_read_register(dev, NRF24_REG_EN_RXADDR);
	nrf24_write_register(dev, NRF24_REG_EN_RXADDR, (uint8_t)(en | (1u << pipe)));
	nrf24_log(dev, "[nrf24] reading pipe %u opened (EN_RXADDR=0x%02X)\n",
	          pipe, nrf24_read_register(dev, NRF24_REG_EN_RXADDR));
	return NRF24_OK;
}

void nrf24_start_listening(nrf24_t *dev)
{
	uint8_t cfg = nrf24_read_register(dev, NRF24_REG_CONFIG);
	nrf24_write_register(dev, NRF24_REG_CONFIG,
	                     (uint8_t)(cfg | NRF24_CONFIG_PWR_UP | NRF24_CONFIG_PRIM_RX));
	nrf24_write_register(dev, NRF24_REG_STATUS,
	                     NRF24_STATUS_RX_DR | NRF24_STATUS_TX_DS | NRF24_STATUS_MAX_RT);
	nrf24_command(dev, NRF24_CMD_FLUSH_RX);

	dev->hal->set_ce(true);
	dev->hal->delay_us(130); /* Tstby2a: settle into RX (active) mode */
	nrf24_log(dev, "[nrf24] listening (CONFIG=0x%02X, CE=high)\n",
	          nrf24_read_register(dev, NRF24_REG_CONFIG));
}

void nrf24_stop_listening(nrf24_t *dev)
{
	dev->hal->set_ce(false);
	dev->hal->delay_us(150);
	uint8_t cfg = nrf24_read_register(dev, NRF24_REG_CONFIG);
	nrf24_write_register(dev, NRF24_REG_CONFIG, (uint8_t)(cfg & ~NRF24_CONFIG_PRIM_RX));
}

bool nrf24_available(nrf24_t *dev)
{
	/* RX FIFO has data when FIFO_STATUS.RX_EMPTY is clear. */
	uint8_t fifo = nrf24_read_register(dev, NRF24_REG_FIFO_STATUS);
	return (fifo & NRF24_FIFO_RX_EMPTY) == 0;
}

nrf24_status_t nrf24_read(nrf24_t *dev, void *buf, uint8_t len)
{
	/* Dynamic payloads: ask how wide the head-of-FIFO payload is. */
	uint8_t tx[2] = { NRF24_CMD_R_RX_PL_WID, NRF24_CMD_NOP };
	uint8_t rx[2] = { 0, 0 };
	dev->hal->set_csn(false);
	dev->hal->spi_transfer(tx, rx, sizeof tx);
	dev->hal->set_csn(true);
	uint8_t width = rx[1];

	if (width == 0 || width > NRF24_MAX_PAYLOAD) {
		/* Corrupt width — datasheet says flush and discard. */
		nrf24_command(dev, NRF24_CMD_FLUSH_RX);
		nrf24_write_register(dev, NRF24_REG_STATUS, NRF24_STATUS_RX_DR);
		return NRF24_ERR_RX_EMPTY;
	}

	uint8_t scratch[NRF24_MAX_PAYLOAD];
	uint8_t cmd = NRF24_CMD_R_RX_PAYLOAD;
	dev->hal->set_csn(false);
	dev->hal->spi_transfer(&cmd, NULL, 1);
	dev->hal->spi_transfer(NULL, scratch, width);
	dev->hal->set_csn(true);

	uint8_t n = (width < len) ? width : len;
	for (uint8_t i = 0; i < n; i++) {
		((uint8_t *)buf)[i] = scratch[i];
	}

	/* Clear the data-ready flag (write 1 to clear). */
	nrf24_write_register(dev, NRF24_REG_STATUS, NRF24_STATUS_RX_DR);
	return NRF24_OK;
}

nrf24_status_t nrf24_write_ack_payload(nrf24_t *dev, uint8_t pipe, const void *buf, uint8_t len)
{
	if (pipe > 5 || buf == NULL || len == 0 || len > NRF24_MAX_PAYLOAD) {
		return NRF24_ERR_PARAM;
	}
	uint8_t cmd = (uint8_t)(NRF24_CMD_W_ACK_PAYLOAD | (pipe & 0x07u));
	dev->hal->set_csn(false);
	dev->hal->spi_transfer(&cmd, NULL, 1);
	dev->hal->spi_transfer((const uint8_t *)buf, NULL, len);
	dev->hal->set_csn(true);
	return NRF24_OK;
}

void nrf24_power_up(nrf24_t *dev)
{
	/* Set PWR_UP and wait Tpd2stby for the crystal to start (<=1.5ms with a good
	 * XTAL) so the first TX after wake isn't lost. No-op if already powered up. */
	uint8_t cfg = nrf24_read_register(dev, NRF24_REG_CONFIG);
	if (!(cfg & NRF24_CONFIG_PWR_UP)) {
		nrf24_write_register(dev, NRF24_REG_CONFIG, (uint8_t)(cfg | NRF24_CONFIG_PWR_UP));
		dev->hal->delay_us(2000);
	}
}

void nrf24_power_down(nrf24_t *dev)
{
	/* CE low + PWR_UP cleared => power-down mode (~uA). Register access still
	 * works over SPI in this state, so presence probes remain valid. */
	dev->hal->set_ce(false);
	uint8_t cfg = nrf24_read_register(dev, NRF24_REG_CONFIG);
	nrf24_write_register(dev, NRF24_REG_CONFIG, (uint8_t)(cfg & ~NRF24_CONFIG_PWR_UP));
}
