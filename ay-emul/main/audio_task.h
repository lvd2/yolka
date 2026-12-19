#pragma once

#include <stdint.h>

/* Audio render task. Pin it to core 1 at high priority. arg is unused. */
void audio_task(void *arg);

/* Per-channel output rate, as configured. */
uint32_t audio_sample_rate(void);

/*
 * Ask the audio task to fade out, ramp the DAC down to 0 V and stop.
 * Blocks until it is done or timeout_ms passes. Used as a shutdown handler
 * before esp_restart().
 */
void audio_shutdown(uint32_t timeout_ms);
