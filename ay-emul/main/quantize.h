/*
 * Float -> unsigned 8-bit conversion for the ESP32 DAC.
 * Input: a value already scaled to DAC codes (128 = mid-scale).
 * Output: 0..255, saturated (never wraps).
 * Portable (no ESP-IDF headers).
 */
#pragma once

#include <stdint.h>

typedef struct {
    float    err;       /* error feedback state */
    uint32_t rng;       /* xorshift32 state for TPDF */
} ay_quant_t;

static inline void ay_quant_init(ay_quant_t *q, uint32_t seed)
{
    q->err = 0.0f;
    q->rng = seed ? seed : 0x12345678u;
}

static inline int ay_quant_clamp(int i)
{
    return i < 0 ? 0 : (i > 255 ? 255 : i);
}

/* Round half up. Values below 0 clamp correctly: (int) truncates toward 0, then clamp. */
static inline uint8_t ay_quant_round(float v)
{
    return (uint8_t)ay_quant_clamp((int)(v + 0.5f));
}

/*
 * First-order error-feedback noise shaping:
 *   u = v - e[n-1];  q = round(u);  e[n] = q - u
 *   => q = v + e[n] - e[n-1], so the noise is shaped by (1 - z^-1) (+6 dB/octave,
 *   zero at DC). The fed-back error is limited to +-1 LSB, so a saturated
 *   sample cannot start a limit cycle.
 * Exact DC input (e.g. digital silence at 128.0) gives a constant output.
 */
static inline uint8_t ay_quant_shape(ay_quant_t *q, float v)
{
    float u = v - q->err;
    int i = ay_quant_clamp((int)(u + 0.5f));
    float e = (float)i - u;
    q->err = e > 1.0f ? 1.0f : (e < -1.0f ? -1.0f : e);
    return (uint8_t)i;
}

/* TPDF dither: sum of two uniform values, +-1 LSB peak. */
static inline uint8_t ay_quant_tpdf(ay_quant_t *q, float v)
{
    uint32_t x = q->rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    q->rng = x;
    float d = ((float)(x & 0xFFFFu) + (float)(x >> 16)) * (1.0f / 65536.0f) - 1.0f;
    return ay_quant_round(v + d);
}
