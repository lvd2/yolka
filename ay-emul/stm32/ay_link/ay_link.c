/*
 * ay_link.c: see ay_link.h. Portable C99.
 */
#include "ay_link.h"

#include <string.h>

static ay_link_write_fn s_write;
static void *s_write_user;
static ay_link_status_fn s_status_cb;
static void *s_status_user;

static ay_parser_t s_rx;
static ay_status_t s_last;
static volatile uint32_t s_nstatus;

static void rx_frame(void *ctx, uint8_t cmd, const uint8_t *payload, uint8_t len)
{
    (void)ctx;
    if (cmd == AY_CMD_STATUS && ay_status_decode(payload, len, &s_last) == 0) {
        s_nstatus++;
        if (s_status_cb) {
            s_status_cb(s_status_user, &s_last);
        }
    }
}

static int rx_header_ok(void *ctx, uint8_t cmd, uint8_t len)
{
    (void)ctx;
    return cmd == AY_CMD_STATUS && len >= AY_STATUS_PAYLOAD_LEN;
}

void ay_link_init(ay_link_write_fn write, void *user)
{
    s_write = write;
    s_write_user = user;
    ay_parser_init(&s_rx, rx_frame, NULL, NULL);
    ay_parser_set_header_check(&s_rx, rx_header_ok);
    s_nstatus = 0;
}

void ay_link_set_status_cb(ay_link_status_fn cb, void *user)
{
    s_status_cb = cb;
    s_status_user = user;
}

static int send(uint8_t cmd, const uint8_t *payload, size_t len)
{
    uint8_t frame[AY_PROTO_MAX_FRAME];
    if (!s_write) {
        return AY_LINK_ERR_INIT;
    }
    size_t n = ay_proto_encode(frame, sizeof(frame), cmd, payload, len);
    if (n == 0) {
        return AY_LINK_ERR_ARG;
    }
    return s_write(s_write_user, frame, n) == 0 ? AY_LINK_OK : AY_LINK_ERR_IO;
}

int ay_reset(void)
{
    return send(AY_CMD_RESET, NULL, 0);
}

int ay_config(uint32_t clock_hz, uint8_t chip, uint8_t stereo, uint8_t master_volume)
{
    uint8_t pl[AY_CONFIG_PAYLOAD_LEN];
    if (chip > AY_CHIP_YM || stereo > AY_STEREO_MONO) {
        return AY_LINK_ERR_ARG;
    }
    ay_put_u32(pl, clock_hz);
    pl[4] = chip;
    pl[5] = stereo;
    pl[6] = master_volume;
    return send(AY_CMD_CONFIG, pl, sizeof(pl));
}

int ay_write_reg(uint8_t reg, uint8_t val)
{
    ay_reg_pair_t p = {reg, val};
    return ay_write_regs(&p, 1);
}

int ay_write_regs(const ay_reg_pair_t *pairs, size_t n)
{
    uint8_t pl[AY_PROTO_MAX_PAYLOAD];
    if (n > 0 && pairs == NULL) {
        return AY_LINK_ERR_ARG;
    }
    while (n > 0) {
        size_t k = n > AY_WRITE_REGS_MAX_PAIRS ? AY_WRITE_REGS_MAX_PAIRS : n;
        for (size_t i = 0; i < k; i++) {
            if (pairs[i].reg > 15) {
                return AY_LINK_ERR_ARG;
            }
            pl[2 * i] = pairs[i].reg;
            pl[2 * i + 1] = pairs[i].val;
        }
        int r = send(AY_CMD_WRITE_REGS, pl, 2 * k);
        if (r != AY_LINK_OK) {
            return r;
        }
        pairs += k;
        n -= k;
    }
    return AY_LINK_OK;
}

int ay_write_regs_at(uint16_t delay_samples, const ay_reg_pair_t *pairs, size_t n)
{
    uint8_t pl[AY_PROTO_MAX_PAYLOAD];
    if (n > 0 && pairs == NULL) {
        return AY_LINK_ERR_ARG;
    }
    uint16_t delay = delay_samples;
    do {
        size_t k = n > AY_WRITE_REGS_AT_MAX_PAIRS ? AY_WRITE_REGS_AT_MAX_PAIRS : n;
        ay_put_u16(pl, delay);
        for (size_t i = 0; i < k; i++) {
            if (pairs[i].reg > 15) {
                return AY_LINK_ERR_ARG;
            }
            pl[2 + 2 * i] = pairs[i].reg;
            pl[2 + 2 * i + 1] = pairs[i].val;
        }
        int r = send(AY_CMD_WRITE_REGS_AT, pl, 2 + 2 * k);
        if (r != AY_LINK_OK) {
            return r;
        }
        pairs += k;
        n -= k;
        delay = 0;          /* continuation frames: same time as the first */
    } while (n > 0);
    return AY_LINK_OK;
}

int ay_frame(const uint8_t regs14[14], int r13_written)
{
    uint8_t pl[AY_FRAME_PAYLOAD_LEN];
    if (regs14 == NULL) {
        return AY_LINK_ERR_ARG;
    }
    memcpy(pl, regs14, 14);
    pl[14] = r13_written ? AY_FRAME_FLAG_R13 : 0u;
    return send(AY_CMD_FRAME, pl, sizeof(pl));
}

int ay_ping(void)
{
    return send(AY_CMD_PING, NULL, 0);
}

void ay_link_rx_byte(uint8_t byte)
{
    ay_parser_feed(&s_rx, &byte, 1);
}

void ay_link_rx_idle(void)
{
    ay_parser_flush(&s_rx);
}

const ay_status_t *ay_link_last_status(void)
{
    return &s_last;
}

uint32_t ay_link_status_count(void)
{
    return s_nstatus;
}
