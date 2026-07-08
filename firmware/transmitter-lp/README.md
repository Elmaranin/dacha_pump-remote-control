# transmitter-lp — low-power field transmitter

A battery-life-first variant of [`../transmitter`](../transmitter). **Same board
(RP2350-Zero), same pins, same on-air protocol** — only the firmware structure
changes. The stock `transmitter` build stays untouched; this is a separate
`transmitter-lp.uf2` target.

## Why it's separate

The stock firmware never sleeps: SMP FreeRTOS with a 1 kHz tick keeps the core
awake ~100 % of the time (~20–35 mA). This variant spends its life in DORMANT
deep-sleep (~1.15 mA at the battery) and only powers up to transmit.

## Design

- **Two run modes, chosen at boot.** USB present at cold boot → **BENCH** (stays
  awake, flashable over USB, serial logs, amber LED). No USB → **FIELD**
  (send one packet, sleep).
- **DORMANT deep-sleep via powman.** The switched core, XIP cache and both SRAM
  banks are powered off; only the always-on domain (LPOSC + AON timer + wake
  logic) stays alive. **Waking powers the core back on and REBOOTS the chip** —
  every FIELD cycle is a fresh boot; no RAM state survives (none is needed).
- **Wake sources:** the AON timer (`LP_IDLE_POLL_MS`, default 15 s) and the
  button (powman GPIO wakeup, active-low). Why we woke is read back from
  powman's latched wake status, so even a quick tap reliably registers.
- **Radio powered down** (`nrf24_power_down`, ~1 µA) between sends; a cold boot
  leaves it in its power-on power-down state and never touches it.
- **48 MHz core clock** while awake — the lowest sys clock that keeps USB
  working (16.5 → 8.3 mA awake-idle).
- **Single-core FreeRTOS + tickless idle** — BENCH blocks on a task
  notification, so the idle task suppresses the tick between events.

## Boot & wake algorithm

Every wake is a reboot, so all behaviour is decided once, at boot:

```text
boot ──► USB connected (only a cold boot waits ~1.5 s for enumeration)?
  ├─ yes ─► BENCH: amber LED, stay awake; button/timer sends blink as below
  └─ no ──► FIELD:
       cold power-up (AON timer not running)?
         ├─ yes ─► blink battery level ×3 ────────────────────► DORMANT
         └─ no ──► woke by button (powman PWRUP latch)?
               ├─ yes ─► send TOGGLE ─► blink ack, 1 s hold ──► DORMANT
               └─ no ──► send STATUS ─► blink ack, 120 ms ────► DORMANT
```

- **Cold power-up** is detected by `powman_timer_is_running()` being false: the
  AON timer keeps ticking through DORMANT and only stops on real power loss.
  A reflash without a power cycle therefore reads as a *wake*, not a cold
  boot — unplug/replug the battery to see the battery blink again.
- **Button wake** is the `powman_hw->pwrup[0]` STATUS bit — latched in the
  always-on domain, so it survives the wake reboot.

### LED indication

| Event | LED | Meaning |
| --- | --- | --- |
| Cold power-up (battery connected) | 3 × 1 s blinks | battery level: **green** ≥ `BAT_GOOD_PCT` (50 %), **blue** 20–50 %, **red** < `BAT_LOW_PCT` (20 %) |
| Button wake (TOGGLE sent) | 1 s hold | ack result: **red** = no ack; else the *new* pump state — **blue** = ON, **green** = OFF |
| Timer wake (STATUS sent, every 15 s) | 120 ms blink | same colours, *current* pump state |
| BENCH boot (USB) | amber, steady | dev mode; each send then blinks as above |

Battery percent is linear on voltage between `BAT_EMPTY_MV` (3500) and
`BAT_FULL_MV` (4200). The LED is dark at all other times — a dark LED in the
field means the transmitter is asleep, which is the normal state.

## Hardware notes / floors

Measured at the battery on the RP2350-Zero:

- **DORMANT floor ≈ 1.15 mA** as built (on-board WS2812 fitted). Of that,
  ≈ 0.85 mA is the RP2350's on-die regulator and always-on domain —
  forum-reported powman floors are 0.65–0.85 mA and the datasheet dormant
  figure is 1.4–1.6 mA, so this is the good end of normal. Going meaningfully
  lower needs external power gating (P-FET latch).
- **On-board WS2812 ≈ 0.3 mA even dark** (measured — the ~1 mA folklore figure
  is wrong). Removing it saves only that 0.3 mA, so it stays fitted: the
  status blinks are worth it. Power-gating its VCC (MOSFET) would reclaim the
  same without losing the LED.
- **RP2350-E9 pad leak:** the deselected nRF24 tri-states MISO, and a floating
  input pad can latch mid-rail and leak up to ~120 µA — so the MISO input
  buffer is disabled just before sleeping (the wake reboot re-enables it).
- **Battery divider** (GP26) sits across the battery permanently; it drains
  `Vbat / (Rtop + Rbottom)`, so keep the resistors ≥ 100 kΩ.
- **LDO dropout** eats the bottom of the 1S range, hence `BAT_EMPTY_MV = 3500`.

## Build / flash

VS Code: **Terminal → Run Task → Flash transmitter-lp (USB)** — builds, reboots
the board into BOOTSEL over USB, and flashes. Terminal equivalent:

```sh
./build.sh                                  # builds all targets
picotool load build/transmitter-lp.uf2 -fx
```

Serial logging is dev-only; build with `LP_DEV=0` for a prod image with no
UART. Measure current (multimeter in series, or a PPK II) idle vs during a
send to verify changes.
