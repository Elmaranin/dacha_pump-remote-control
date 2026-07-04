# Pump Remote Control (prc)

Remote control of a water pump over **nRF24L01+** radio, built on **RP2350**
(Raspberry Pi Pico 2 family) boards with FreeRTOS-SMP and the Pico SDK.

- **One receiver** — a bare **Waveshare RP2350-Zero** at the pump. It drives the
  pump relay/contactor and streams activity logs to the PC over USB-CDC serial.
- **One (or more) transmitters**, in two variants:
  - **field** (`transmitter`) — a battery-powered **RP2350-Zero** (same bare
    board as the receiver), no screen. A single button sends `TOGGLE`; two WS2812
    LEDs show link/heartbeat and battery level.
  - **bench/dev** (`transmitter-dev-lcd`) — a **Waveshare RP2350-LCD-1.47-A**
    handheld. A rotary encoder picks ON/OFF/TOGGLE/STATUS and the ST7789 LCD shows
    link status, pump state, and radio signal strength.

```
   [field tx: RP2350-Zero]  button + 2× WS2812  ──┐
                                                   ├─ nRF24L01+ ─►  [receiver: RP2350-Zero] ──► pump relay
   [bench tx: RP2350-LCD-1.47-A]  LCD: status ────┘    2.4 GHz          USB serial logs ──► PC
```

## Repository layout

A **monorepo**: shared code at the root is compiled into both firmware images —
no copy-paste between devices.

```
pump-remote-control/
├── CMakeLists.txt              builds receiver + transmitter + transmitter-dev-lcd
├── FreeRTOSConfig.h            SMP config (both Cortex-M33 cores)
├── pico_sdk_import.cmake       locates the Pico SDK
├── FreeRTOS_Kernel_import.cmake locates the kernel + selects the RP2350 port
├── build.sh                    env vars + cmake + ninja
├── lib/
│   ├── nrf24/          Platform-agnostic nRF24L01+ driver (no Pico SDK deps).
│   │                   SPI / GPIO / delay are injected via nrf24_hal_t.
│   └── prc-protocol/   Shared on-air message format (commands, status).
├── firmware/
│   ├── common/         nrf24_pico_hal.c (radio HAL glue) + status_led.c /
│   │                   ws2812.pio (WS2812 driver, shared by all boards).
│   ├── receiver/       RP2350-Zero pump-side firmware (main.c, board_config.h,
│   │                   docs/wiring.md).
│   ├── transmitter/    RP2350-Zero field handheld — button + 2× WS2812
│   │                   (main.c, board_config.h, docs/wiring.md).
│   └── transmitter-dev-lcd/  RP2350-LCD-1.47-A bench handheld — ST7789 + encoder
│                       (main.c, st7789.*, board_config.h, docs/wiring.md).
└── docs/
    ├── protocol.md     On-air protocol description.
    └── wiring.md       Wiring overview: nRF24 module pinout + power, links to
                        each board's own firmware/<board>/docs/wiring.md.
```

### Why the shared libs are platform-agnostic

`lib/nrf24` and `lib/prc-protocol` contain **no** Pico SDK code. The driver
talks to the radio through a small `nrf24_hal_t` struct of function pointers
that each firmware fills in (here via `firmware/common/nrf24_pico_hal.c`). The
same object code is reusable and trivially unit-testable on a PC.

## Prerequisites (one-time)

Same toolchain as the reference `rp2350/testProject`. You need two source trees
and the env vars pointing at them:

1. **Pico SDK ≥ 2.0** — e.g. `~/.pico-sdk/sdk/2.2.0` (fetched by the VS Code
   "Raspberry Pi Pico" extension).
2. **FreeRTOS-Kernel** with the RP2350 ports — use the Raspberry Pi fork
   (`raspberrypi/FreeRTOS-Kernel`), which carries `RP2350_ARM_NTZ`.
   ```bash
   git clone --depth 1 https://github.com/raspberrypi/FreeRTOS-Kernel.git
   ```
3. Export the paths (defaults baked into `build.sh`):
   ```bash
   export PICO_SDK_PATH=~/.pico-sdk/sdk/2.2.0
   export FREERTOS_KERNEL_PATH=~/work/diy/rp2350/FreeRTOS-Kernel
   export PICO_TOOLCHAIN_PATH=/Applications/ArmGNUToolchain/13.2.Rel1/arm-none-eabi
   ```

## Build

```bash
./build.sh
# -> build/receiver.uf2  build/transmitter.uf2  build/transmitter-dev-lcd.uf2
```

The **field transmitter** (`transmitter.uf2`) builds in prod or dev mode (the
other two targets are unaffected):

```bash
./build.sh                 # prod (default): on-board LED off, fast boot
DEV=1 ./build.sh           # dev: on-board WS2812 mirrors the link status
DEV=1 DEBUG=1 ./build.sh   # dev + wait for the USB serial monitor at boot
```

See [`firmware/transmitter/README.md`](firmware/transmitter/README.md#build-modes)
for what each mode changes.

## Flash

**VS Code tasks (recommended)** — *Terminal → Run Task → …*. Each task **builds the
right image (in the right mode) and then flashes it** over USB via `picotool`;
`-f` reboots a running board into the bootloader automatically, so you don't hold
BOOTSEL or drag any file:

| Task | Flashes | Transmitter mode |
| --- | --- | --- |
| `Flash receiver (USB)` | `receiver.uf2` | — |
| `Flash transmitter: prod (USB)` | `transmitter.uf2` | prod |
| `Flash transmitter: DEV (USB)` | `transmitter.uf2` | dev |
| `Flash transmitter: DEV+DEBUG (USB)` | `transmitter.uf2` | dev + waited serial |
| `Flash transmitter-dev-lcd (USB)` | `transmitter-dev-lcd.uf2` | — |

There are matching build-only tasks (`Build: prod`, `Build: transmitter DEV`,
`Build: transmitter DEV+DEBUG`). The `Flash` task (no suffix) programs the
extension's selected target over an **SWD debug probe** instead of USB.

**Terminal equivalent** — `picotool load build/<image>.uf2 -fx` (after `./build.sh`,
or `DEV=1 ./build.sh` for a dev transmitter). **Manual fallback** — hold BOOTSEL
while plugging in USB and copy the `.uf2` onto the `RP2350` drive.

The three images:

- `receiver.uf2`            → RP2350-Zero (pump). Open the USB serial port for logs.
- `transmitter.uf2`         → RP2350-Zero field handheld. LED0 = link/heartbeat,
  LED1 = battery; the button sends `TOGGLE`.
- `transmitter-dev-lcd.uf2` → RP2350-LCD-1.47-A bench handheld. The LCD shows
  status + signal strength; the encoder picks the command.

## Status

**Scaffolding** — relocated from STM32 to RP2350 and building both firmware
images on the verified Pico-SDK 2.2 + FreeRTOS-SMP toolchain. The UI, logging,
pump relay, protocol (en/de)coding and HAL wiring are live; the nRF24L01+
driver (`lib/nrf24/nrf24.c`) is still a **stub**, so the radio link is
*simulated* in each firmware (clearly marked) until the driver is implemented.
At that point the signal strength should come from the nRF24 auto-retransmit
count (`OBSERVE_TX.ARC_CNT`) and the `RPD` bit, and the receiver should reply
via the radio ack payload instead of the simulated path.
