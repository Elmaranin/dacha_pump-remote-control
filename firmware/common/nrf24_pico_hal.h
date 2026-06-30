#pragma once
//
// Pico-SDK implementation of the platform-agnostic nrf24_hal_t interface.
// Both firmware images share this; the actual pins/SPI port come from each
// target's board_config.h (NRF_SPI_PORT, NRF_PIN_*).
//
#include "nrf24.h"

// Configure the SPI peripheral + CE/CSN GPIOs for the radio. Call once before
// nrf24_init().
void nrf24_pico_hal_init_pins(void);

// The HAL vtable to hand to nrf24_init(). Backed by static storage.
const nrf24_hal_t *nrf24_pico_hal(void);
