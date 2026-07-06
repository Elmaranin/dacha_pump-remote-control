cmake_minimum_required(VERSION 3.13)

# Pump Remote Control — three RP2350 firmware images from one tree:
#
#   receiver            RP2350-Zero at the pump. USB-CDC serial logs to the PC,
#                       drives the pump relay. No display.
#   transmitter         RP2350-Zero field handheld (battery). Single TOGGLE
#                       button + two WS2812 LEDs (link status / battery). No
#                       display.
#   transmitter-dev-lcd Waveshare RP2350-LCD-1.47-A bench handheld. ST7789 LCD
#                       shows transmit status + link signal strength, with a
#                       rotary-encoder command selector.
#
# All share lib/nrf24 (radio driver) and lib/prc-protocol (on-air format),
# and the Pico-SDK glue in firmware/common. Each target gets its own
# board_config.h via a per-target include directory.

# Target the RP2350 / Pico 2 (Arm Cortex-M33 secure build).
set(PICO_BOARD pico2 CACHE STRING "Board type")
set(PICO_PLATFORM rp2350-arm-s CACHE STRING "Pico platform")

# == DO NOT EDIT THE FOLLOWING LINES for the Raspberry Pi Pico VS Code Extension to work ==
if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.2.0)
set(toolchainVersion 13_2_Rel1)
set(picotoolVersion 2.2.0)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if (EXISTS ${picoVscode})
    include(${picoVscode})
endif()
# ========================================================================================

# When the extension runs CMake it doesn't know about FREERTOS_KERNEL_PATH the
# way build.sh does, so default it here (env var / -D still override).
if (NOT FREERTOS_KERNEL_PATH AND NOT DEFINED ENV{FREERTOS_KERNEL_PATH})
    set(FREERTOS_KERNEL_PATH "${USERHOME}/work/diy/rp2350/FreeRTOS-Kernel")
endif ()

include(pico_sdk_import.cmake)
include(FreeRTOS_Kernel_import.cmake)

project(pump-remote-control C CXX ASM)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

pico_sdk_init()

# ---- shared code, compiled once into a static lib --------------------------
# Platform-agnostic: no Pico SDK headers here, only the nrf24_hal_t callbacks.
add_library(prc_shared STATIC
    lib/nrf24/nrf24.c
    lib/prc-protocol/prc_protocol.c
)
target_include_directories(prc_shared PUBLIC
    ${CMAKE_CURRENT_LIST_DIR}/lib/nrf24
    ${CMAKE_CURRENT_LIST_DIR}/lib/prc-protocol
)

# ---- helper: apply the common Pico/FreeRTOS/radio wiring to a target -------
# `board_dir` provides that target's board_config.h.
function(prc_configure_target tgt board_dir)
    target_include_directories(${tgt} PRIVATE
        ${board_dir}
        ${CMAKE_CURRENT_LIST_DIR}/firmware/common
        ${CMAKE_CURRENT_LIST_DIR}            # FreeRTOSConfig.h
    )
    # WS2812 status LED (PIO-driven); the .pio header lands in the build dir.
    target_sources(${tgt} PRIVATE
        ${CMAKE_CURRENT_LIST_DIR}/firmware/common/status_led.c
    )
    pico_generate_pio_header(${tgt}
        ${CMAKE_CURRENT_LIST_DIR}/firmware/common/ws2812.pio
    )
    target_link_libraries(${tgt}
        prc_shared
        pico_stdlib
        hardware_spi
        hardware_dma
        hardware_pio
        FreeRTOS-Kernel
        FreeRTOS-Kernel-Heap4
    )
    # stdio over USB CDC (serial to the PC); UART off.
    pico_enable_stdio_usb(${tgt} 1)
    pico_enable_stdio_uart(${tgt} 0)
    pico_add_extra_outputs(${tgt})
endfunction()

# ---- receiver: pump-side, USB serial logs, no display ----------------------
add_executable(receiver
    firmware/receiver/main.c
    firmware/common/nrf24_pico_hal.c
)
prc_configure_target(receiver ${CMAKE_CURRENT_LIST_DIR}/firmware/receiver)

# ---- transmitter: RP2350-Zero field handheld (button + 2x WS2812, no display)
add_executable(transmitter
    firmware/transmitter/main.c
    firmware/common/nrf24_pico_hal.c
)
prc_configure_target(transmitter ${CMAKE_CURRENT_LIST_DIR}/firmware/transmitter)
target_link_libraries(transmitter hardware_adc)   # battery voltage sense

# Field-transmitter build modes (default = prod). Pass via build.sh env vars
# (DEV=1 ./build.sh) or directly (-DDEV=1 -DDEBUG=1):
#   prod (default)     on-board GP16 LED undriven, fast boot.
#   DEV=1              also mirror the LED0 status onto the on-board GP16 LED.
#   DEV=1 DEBUG=1      additionally wait at boot for the USB serial monitor.
# These only affect the `transmitter` target (PRC_DEV / PRC_DEBUG in its source).
option(DEV   "Field transmitter: dev mode (mirror status onto the on-board LED)" OFF)
option(DEBUG "Field transmitter: with DEV, wait for the USB serial monitor at boot" OFF)
if(DEV)
    target_compile_definitions(transmitter PRIVATE PRC_DEV=1)
    message(STATUS "transmitter: DEV build (on-board LED mirrors status)")
    if(DEBUG)
        target_compile_definitions(transmitter PRIVATE PRC_DEBUG=1)
        message(STATUS "transmitter: DEBUG build (boot waits for USB serial)")
    endif()
elseif(DEBUG)
    message(WARNING "DEBUG=1 has no effect without DEV=1 — ignoring")
endif()

# ---- transmitter-dev-lcd: bench handheld with ST7789 LCD + rotary encoder ---
add_executable(transmitter-dev-lcd
    firmware/transmitter-dev-lcd/main.c
    firmware/transmitter-dev-lcd/st7789.c
    firmware/common/nrf24_pico_hal.c
)
prc_configure_target(transmitter-dev-lcd ${CMAKE_CURRENT_LIST_DIR}/firmware/transmitter-dev-lcd)

# ---- transmitter-lp: low-power field handheld -------------------------------
# Same board/pins as `transmitter`, but restructured for battery life: SINGLE
# task, event-driven, and its own FreeRTOSConfig.h (single-core + tickless idle).
# That config lives in firmware/transmitter-lp/ and — because prc_configure_target
# puts the board dir FIRST on the include path — overrides the root SMP config
# for THIS target only (the kernel is compiled per-target via INTERFACE sources).
add_executable(transmitter-lp
    firmware/transmitter-lp/main.c
    firmware/common/nrf24_pico_hal.c
)
prc_configure_target(transmitter-lp ${CMAKE_CURRENT_LIST_DIR}/firmware/transmitter-lp)
target_link_libraries(transmitter-lp hardware_adc hardware_powman)   # battery ADC + DORMANT deep-sleep

# transmitter-lp dev/prod: LP_DEV=1 (default) enables USB serial logs; LP_DEV=0 is
# a prod image with no serial output. USB itself stays enabled either way so the
# board is still flashable over USB (BENCH mode). Pass -DLP_DEV=0 (or env) for prod.
option(LP_DEV "transmitter-lp: enable USB serial logs (0 = prod, no UART)" ON)
if(LP_DEV)
    target_compile_definitions(transmitter-lp PRIVATE PRC_LP_DEV=1)
    message(STATUS "transmitter-lp: DEV build (USB serial logs)")
else()
    message(STATUS "transmitter-lp: PROD build (no serial logs)")
endif()
