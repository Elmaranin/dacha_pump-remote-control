/*
 * prc_protocol.c — (de)serialization for the on-air message format.
 * Little-endian, fixed layout. No platform dependency.
 */
#include "prc_protocol.h"

bool prc_command_encode(const prc_command_t *cmd, uint8_t *out)
{
	if (cmd == NULL || out == NULL) {
		return false;
	}
	out[0] = cmd->version;
	out[1] = cmd->node_id;
	out[2] = cmd->command;
	out[3] = cmd->seq;
	out[4] = (uint8_t)(cmd->run_seconds & 0xFFu);
	out[5] = (uint8_t)(cmd->run_seconds >> 8);
	return true;
}

bool prc_command_decode(const uint8_t *in, prc_command_t *cmd)
{
	if (in == NULL || cmd == NULL) {
		return false;
	}
	cmd->version     = in[0];
	cmd->node_id     = in[1];
	cmd->command     = in[2];
	cmd->seq         = in[3];
	cmd->run_seconds = (uint16_t)(in[4] | ((uint16_t)in[5] << 8));
	return cmd->version == PRC_PROTOCOL_VERSION;
}

bool prc_status_encode(const prc_status_t *st, uint8_t *out)
{
	if (st == NULL || out == NULL) {
		return false;
	}
	out[0] = st->version;
	out[1] = st->pump_state;
	out[2] = st->ack_seq;
	out[3] = (uint8_t)(st->remaining_seconds & 0xFFu);
	out[4] = (uint8_t)(st->remaining_seconds >> 8);
	return true;
}

bool prc_status_decode(const uint8_t *in, prc_status_t *st)
{
	if (in == NULL || st == NULL) {
		return false;
	}
	st->version           = in[0];
	st->pump_state        = in[1];
	st->ack_seq           = in[2];
	st->remaining_seconds = (uint16_t)(in[3] | ((uint16_t)in[4] << 8));
	return st->version == PRC_PROTOCOL_VERSION;
}
