# On-air protocol

Two layers stacked:

1. **Link layer** — the nRF24L01+ radio in **Enhanced ShockBurst (ESB)** mode:
   addressing, CRC, auto-ack, auto-retransmit and **ack payloads** are all handled
   by the radio hardware. Configured in [`lib/nrf24`](../lib/nrf24).
2. **Application layer** — the `prc_command_t` / `prc_status_t` byte layouts in
   [`lib/prc-protocol`](../lib/prc-protocol). The radio doesn't know what these
   bytes mean; this is purely what each side puts in the packet.

One receiver, one or more transmitters.

## Link configuration

Both ends bring the radio up identically (see `nrf24_init`). Mismatch on **any**
of these means the two radios can't talk:

| Parameter | Value | Register / macro |
| --- | --- | --- |
| RF channel | 76 → **2476 MHz** | `RF_CH` |
| Data rate | **250 kbps** (max range; ~9 dB better RX sensitivity than 1 Mbps) | `RF_SETUP` |
| Output power | 0 dBm | `RF_SETUP` |
| CRC | 2 bytes, enabled | `CONFIG` (`EN_CRC`+`CRCO`) |
| Address width | 5 bytes | `SETUP_AW` |
| Auto-ack | on, all pipes | `EN_AA` |
| Auto-retransmit | 1500 µs delay, **15 retries** | `SETUP_RETR` |
| Dynamic payload | on | `FEATURE` `EN_DPL` + `DYNPD` |
| Ack payload | on | `FEATURE` `EN_ACK_PAY` |

## Roles & addressing

- The **receiver** listens on a single 5-byte address `"PRCrx"` (reading pipe 1).
- Every **transmitter** sets that same address as its TX address (and on RX pipe 0,
  so it can receive the auto-ack). Transmitters distinguish themselves with a
  unique `node_id`, carried **in the payload**, not via a separate radio address.
- So all transmitters share one on-air address; the receiver tells them apart by
  `node_id`. (True multi-transmitter concurrency would need higher-level
  arbitration — see *Not yet implemented*.)

## Transaction flow

A command and its status reply are a **single radio exchange**: the receiver's
status rides back inside the ESB ack payload.

```
transmitter                            receiver (PRIM_RX, always listening)
   |   prc_command_t (6 bytes)            |
   |------------------------------------->|  hardware checks CRC + address,
   |                                      |  AUTO-ACKs (+ preloaded payload),
   |   prc_status_t (5 bytes, ack PL)     |  firmware actuates pump / reads state
   |<-------------------------------------|
  TX_DS set = delivered                   nrf24_write_ack_payload() preloaded it
```

**The ack payload is always one packet behind.** When the receiver handles command
*N*, the status it preloads goes out attached to the ack of command *N+1* (the
radio can only attach an already-queued payload). Consequences:

- The very first reply after boot is an **empty ack** (nothing preloaded yet).
- Each status the transmitter reads is one cycle old. For a steady poll loop
  (~every 850 ms) this is invisible.
- `STATUS` (cmd = 3) exists precisely so the transmitter can keep polling — and
  keep fresh status flowing back on the acks — without changing the pump.

## Messages

Both structs serialize little-endian to a fixed layout
([`prc_protocol.c`](../lib/prc-protocol/prc_protocol.c)). Decode rejects a frame
whose `version` byte != `PRC_PROTOCOL_VERSION` (currently `1`).

### Command (transmitter → receiver) — 6 bytes

| offset | field | notes |
| --- | --- | --- |
| 0 | version | `PRC_PROTOCOL_VERSION` |
| 1 | node_id | sender id 1..254 (0 = receiver, 255 = broadcast) |
| 2 | command | see *Commands* |
| 3 | seq | rolling 0..255 counter (dedup / match) |
| 4..5 | run_seconds | auto-off timer, 0 = no timer (see TODO) |

### Status (receiver → transmitter, ack payload) — 5 bytes

| offset | field | notes |
| --- | --- | --- |
| 0 | version | `PRC_PROTOCOL_VERSION` |
| 1 | pump_state | see *Pump states* |
| 2 | ack_seq | echoes the `seq` it answers |
| 3..4 | remaining_seconds | time left on a timer (see TODO) |

### Commands (`command` byte)

| value | name | effect on receiver |
| --- | --- | --- |
| 0 | `PUMP_OFF` | pump → OFF |
| 1 | `PUMP_ON` | pump → ON |
| 2 | `PUMP_TOGGLE` | flip current state |
| 3 | `STATUS` | no change, just report state |

### Pump states (`pump_state` byte)

| value | name | meaning |
| --- | --- | --- |
| 0 | `PUMP_OFF` | off |
| 1 | `PUMP_ON` | running |
| 2 | `PUMP_FAULT` | protection tripped (dry-run / overcurrent) |

## Reliability

- **Delivery** is confirmed by ESB auto-ack: `nrf24_write()` returns success only
  when the radio sets `TX_DS` (ack received); otherwise `MAX_RT` after 15 retries.
- **Link quality** is read from the retransmit count `OBSERVE_TX.ARC_CNT`
  (`nrf24_last_arc()`): 0 = first-try, 15 = gave up. The transmitter maps it to a
  signal indicator (`100 − arc·100/15`) — the LCD signal bars on the bench unit,
  serial-logged on the field unit.
- **Dedup**: `seq` lets the receiver ignore a duplicate command that arrives twice
  (e.g. an ack was lost and the command effectively re-sent). `ack_seq` lets the
  transmitter match a status to the command it answered.

## Not yet implemented

- `run_seconds` / `remaining_seconds` auto-off timer (fields exist, receiver always
  sends 0).
- `PRC_PUMP_FAULT` detection (dry-run / overcurrent) and how it clears.
- Multi-transmitter arbitration — they currently share one address with no
  collision avoidance beyond ESB's own retransmit.
- IRQ-driven RX/TX (the driver polls `STATUS`; the radio's IRQ pin is unused).
- Receiver-side `seq` dedup (the field is defined and echoed, but the receiver does
  not yet suppress repeats).
