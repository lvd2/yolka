#pragma once

#include <stdint.h>

/* Parse the Kconfig pin lists and set up the GPIOs (no-op unless CONFIG_AY_IO_MIRROR). */
void io_ports_init(void);

/*
 * Mirror the AY I/O ports. R7 bit 6 = port A is output, bit 7 = port B is output.
 * Called from the audio task on writes to R7/R14/R15. Only touches GPIOs whose
 * state changed. Does nothing unless CONFIG_AY_IO_MIRROR is set.
 */
void io_ports_apply(uint8_t r7, uint8_t r14, uint8_t r15);
