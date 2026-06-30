/*
 * prc_protocol.h — On-air message format for Pump Remote Control.
 *
 * Shared by the receiver and every transmitter so both ends agree on the byte
 * layout. Pure data + (de)serialization; no radio or platform dependency.
 *
 * Flow:
 *   transmitter --(prc_command_t)--> receiver
 *   receiver    --(prc_status_t, in nRF24 ack payload)--> transmitter
 */
#ifndef PRC_PROTOCOL_H
#define PRC_PROTOCOL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PRC_PROTOCOL_VERSION 1u

/* Each transmitter is assigned a unique id at build/flash time. */
typedef uint8_t prc_node_id_t;
#define PRC_NODE_RECEIVER   0u   /* eserved for the receiver */
#define PRC_NODE_BROADCAST  0xFFu

/* Commands a transmitter can send to the receiver. */
typedef enum {
	PRC_CMD_PUMP_OFF    = 0,
	PRC_CMD_PUMP_ON     = 1,
	PRC_CMD_PUMP_TOGGLE = 2,
	PRC_CMD_STATUS      = 3, /* ask the receiver to report state, no change */
} prc_command_kind_t;

/* Pump state reported by the receiver. */
typedef enum {
	PRC_PUMP_OFF   = 0,
	PRC_PUMP_ON    = 1,
	PRC_PUMP_FAULT = 2, /* e.g. dry-run / overcurrent protection tripped */
} prc_pump_state_t;

/* Transmitter -> receiver. */
typedef struct {
	uint8_t            version;  /* PRC_PROTOCOL_VERSION */
	prc_node_id_t      node_id;  /* who is asking */
	uint8_t            command;  /* prc_command_kind_t */
	uint8_t            seq;      /* rolls over; lets the receiver drop dupes */
	/* Optional: run pump for N seconds then auto-off (0 = until told otherwise). */
	uint16_t           run_seconds;
} prc_command_t;

/* Receiver -> transmitter (carried as an nRF24 ack payload). */
typedef struct {
	uint8_t            version;
	uint8_t            pump_state;   /* prc_pump_state_t */
	uint8_t            ack_seq;      /* echoes the command seq it answers */
	uint16_t          remaining_seconds; /* time left if running on a timer */
} prc_status_t;

/* Wire sizes — keep well under NRF24 32-byte payload. */
#define PRC_COMMAND_WIRE_SIZE 6u
#define PRC_STATUS_WIRE_SIZE  5u

/* Serialize/deserialize to a fixed little-endian byte layout. `out`/`in` must be
 * at least the corresponding *_WIRE_SIZE bytes. Return false on bad args/version. */
bool prc_command_encode(const prc_command_t *cmd, uint8_t *out);
bool prc_command_decode(const uint8_t *in, prc_command_t *cmd);
bool prc_status_encode(const prc_status_t *st, uint8_t *out);
bool prc_status_decode(const uint8_t *in, prc_status_t *st);

#ifdef __cplusplus
}
#endif

#endif /* PRC_PROTOCOL_H */
