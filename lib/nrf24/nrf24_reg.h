/*
 * nrf24_reg.h — nRF24L01+ register map and command set.
 * Pure constants; no code, no platform deps.
 */
#ifndef PRC_NRF24_REG_H
#define PRC_NRF24_REG_H

/* SPI commands */
#define NRF24_CMD_R_REGISTER       0x00 /* | reg addr */
#define NRF24_CMD_W_REGISTER       0x20 /* | reg addr */
#define NRF24_CMD_R_RX_PAYLOAD     0x61
#define NRF24_CMD_W_TX_PAYLOAD     0xA0
#define NRF24_CMD_FLUSH_TX         0xE1
#define NRF24_CMD_FLUSH_RX         0xE2
#define NRF24_CMD_REUSE_TX_PL      0xE3
#define NRF24_CMD_R_RX_PL_WID      0x60
#define NRF24_CMD_W_ACK_PAYLOAD    0xA8 /* | pipe */
#define NRF24_CMD_W_TX_PAYLOAD_NOACK 0xB0
#define NRF24_CMD_NOP              0xFF

/* Registers */
#define NRF24_REG_CONFIG           0x00
#define NRF24_REG_EN_AA            0x01
#define NRF24_REG_EN_RXADDR        0x02
#define NRF24_REG_SETUP_AW         0x03
#define NRF24_REG_SETUP_RETR       0x04
#define NRF24_REG_RF_CH            0x05
#define NRF24_REG_RF_SETUP         0x06
#define NRF24_REG_STATUS           0x07
#define NRF24_REG_OBSERVE_TX       0x08
#define NRF24_REG_RPD              0x09
#define NRF24_REG_RX_ADDR_P0       0x0A
#define NRF24_REG_RX_ADDR_P1       0x0B
#define NRF24_REG_TX_ADDR          0x10
#define NRF24_REG_RX_PW_P0         0x11
#define NRF24_REG_FIFO_STATUS      0x17
#define NRF24_REG_DYNPD            0x1C
#define NRF24_REG_FEATURE          0x1D

/* CONFIG bits */
#define NRF24_CONFIG_PRIM_RX       (1u << 0)
#define NRF24_CONFIG_PWR_UP        (1u << 1)
#define NRF24_CONFIG_CRCO          (1u << 2) /* 0 = 1-byte CRC, 1 = 2-byte CRC */
#define NRF24_CONFIG_EN_CRC        (1u << 3)

/* STATUS bits */
#define NRF24_STATUS_TX_FULL       (1u << 0)
#define NRF24_STATUS_MAX_RT        (1u << 4)
#define NRF24_STATUS_TX_DS         (1u << 5)
#define NRF24_STATUS_RX_DR         (1u << 6)
#define NRF24_STATUS_RX_P_NO_MASK  (0x07u << 1) /* pipe number of payload in RX FIFO */
#define NRF24_STATUS_RX_P_NO_EMPTY (0x07u << 1) /* RX_P_NO == 0b111 => FIFO empty */

/* FIFO_STATUS bits */
#define NRF24_FIFO_RX_EMPTY        (1u << 0)
#define NRF24_FIFO_RX_FULL         (1u << 1)
#define NRF24_FIFO_TX_FULL         (1u << 5)

/* SETUP_AW: address width (bytes). */
#define NRF24_SETUP_AW_5BYTES      0x03u

/* SETUP_RETR: auto-retransmit. ARD in 250us steps (<<4), ARC = count (0..15).
 * Fewer retries = shorter TX-current storm on a lost link (less module brownout),
 * at the cost of tolerating fewer dropped acks before reporting a failed send. */
#define NRF24_SETUP_RETR_1500US_15 0x5Fu /* 1500us delay, 15 retries */
#define NRF24_SETUP_RETR_1500US_5  0x55u /* 1500us delay, 5 retries */

/* RF_SETUP: data rate + output power. nRF24L01+ encoding.
 * Data rate: DR_HIGH=0,DR_LOW=0 => 1 Mbps; =1 => 2 Mbps; DR_LOW=1 => 250 kbps.
 * Lower rate = better receiver sensitivity = longer range. */
#define NRF24_RF_DR_LOW            (1u << 5)
#define NRF24_RF_DR_HIGH           (1u << 3)
#define NRF24_RF_PWR_0DBM          (0x03u << 1)
#define NRF24_RF_SETUP_1MBPS_0DBM    (NRF24_RF_PWR_0DBM) /* DR_LOW=DR_HIGH=0 */
#define NRF24_RF_SETUP_250KBPS_0DBM  (NRF24_RF_DR_LOW | NRF24_RF_PWR_0DBM) /* ~9dB more range */

/* FEATURE bits (enable dynamic payloads + ack payloads). */
#define NRF24_FEATURE_EN_DYN_ACK   (1u << 0)
#define NRF24_FEATURE_EN_ACK_PAY   (1u << 1)
#define NRF24_FEATURE_EN_DPL       (1u << 2)

/* Pipe bitmasks for EN_AA / EN_RXADDR / DYNPD. */
#define NRF24_PIPE0                (1u << 0)
#define NRF24_PIPE1                (1u << 1)
#define NRF24_PIPE_ALL             0x3Fu

#endif /* PRC_NRF24_REG_H */
