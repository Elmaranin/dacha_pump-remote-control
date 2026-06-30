# lib/prc-protocol

The shared **on-air message format** so the receiver and all transmitters agree on
bytes. Pure data structures + fixed little-endian (de)serialization — no radio, no
platform headers. Trivially unit-testable on a PC.

- `prc_command_t` — transmitter → receiver (ON / OFF / TOGGLE / STATUS, node id, seq,
  optional run-timer).
- `prc_status_t` — receiver → transmitter, returned inside the nRF24 **ack payload**
  (pump state, echoed seq, remaining run time).

See [../../docs/protocol.md](../../docs/protocol.md) for the protocol description.
