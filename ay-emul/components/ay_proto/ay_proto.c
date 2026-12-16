/*
 * ay_proto.c: see ay_proto.h. Portable C99.
 */
#include "ay_proto.h"

#include <string.h>

/* ------------------------------------------------------------------ CRC */

uint8_t ay_crc8_update(uint8_t crc, uint8_t byte)
{
    crc ^= byte;
    for (int i = 0; i < 8; i++) {
        crc = (crc & 0x80u) ? (uint8_t)((crc << 1) ^ 0x07u) : (uint8_t)(crc << 1);
    }
    return crc;
}

uint8_t ay_crc8(uint8_t crc, const uint8_t *data, size_t len)
{
    while (len--) {
        crc = ay_crc8_update(crc, *data++);
    }
    return crc;
}

/* --------------------------------------------------------------- encode */

size_t ay_proto_encode(uint8_t *out, size_t out_size, uint8_t cmd,
                       const uint8_t *payload, size_t len)
{
    if (out == NULL || len > AY_PROTO_MAX_PAYLOAD || out_size < len + AY_PROTO_OVERHEAD) {
        return 0;
    }
    if (len > 0 && payload == NULL) {
        return 0;
    }
    out[0] = AY_PROTO_SYNC;
    out[1] = cmd;
    out[2] = (uint8_t)len;
    if (len > 0) {
        memmove(&out[3], payload, len);     /* memmove: payload may already sit in out[3] */
    }
    out[3 + len] = ay_crc8(0, &out[1], len + 2);
    return len + AY_PROTO_OVERHEAD;
}

/* --------------------------------------------------------------- parser */

enum {
    ST_SYNC = 0,
    ST_CMD,
    ST_LEN,
    ST_PAYLOAD,
    ST_CRC,
};

void ay_parser_init(ay_parser_t *p, ay_frame_cb_t on_frame, ay_error_cb_t on_error, void *ctx)
{
    memset(p, 0, sizeof(*p));
    p->on_frame = on_frame;
    p->on_error = on_error;
    p->ctx = ctx;
}

void ay_parser_reset(ay_parser_t *p)
{
    p->state = ST_SYNC;
    p->raw_len = 0;
    p->len = 0;
    p->crc = 0;
}

void ay_parser_set_header_check(ay_parser_t *p, ay_header_cb_t check_header)
{
    p->check_header = check_header;
}

int ay_proto_device_header_ok(uint8_t cmd, uint8_t len)
{
    switch (cmd) {
    case AY_CMD_WRITE_REGS:
        return (len % 2u) == 0u;                    /* n pairs (n may be 0) */
    case AY_CMD_WRITE_REGS_AT:
        return len >= 2u && (len % 2u) == 0u;       /* u16 delay + n pairs */
    case AY_CMD_FRAME:
        return len == AY_FRAME_PAYLOAD_LEN;
    case AY_CMD_RESET:
    case AY_CMD_PING:
        return len == 0u;
    case AY_CMD_CONFIG:
        return len == AY_CONFIG_PAYLOAD_LEN;
    default:
        return 0;
    }
}

typedef enum {
    STEP_OK = 0,        /* byte consumed (or skipped) */
    STEP_ERROR,         /* frame dropped; raw[1..raw_len-1] must be rescanned */
} step_result_t;

static step_result_t parser_step(ay_parser_t *p, uint8_t b)
{
    switch (p->state) {
    case ST_SYNC:
        if (b == AY_PROTO_SYNC) {
            p->raw[0] = b;
            p->raw_len = 1;
            p->crc = 0;
            p->state = ST_CMD;
        } else {
            p->skipped++;
        }
        return STEP_OK;

    case ST_CMD:
        p->raw[p->raw_len++] = b;
        p->crc = ay_crc8_update(p->crc, b);
        p->state = ST_LEN;
        return STEP_OK;

    case ST_LEN:
        p->raw[p->raw_len++] = b;
        if (b > AY_PROTO_MAX_PAYLOAD ||
            (p->check_header && !p->check_header(p->ctx, p->raw[1], b))) {
            if (p->on_error) {
                p->on_error(p->ctx, AY_PARSE_ERR_LEN);
            }
            return STEP_ERROR;
        }
        p->crc = ay_crc8_update(p->crc, b);
        p->len = b;
        p->state = (b == 0) ? ST_CRC : ST_PAYLOAD;
        return STEP_OK;

    case ST_PAYLOAD:
        p->raw[p->raw_len++] = b;
        p->crc = ay_crc8_update(p->crc, b);
        if (p->raw_len == 3u + p->len) {
            p->state = ST_CRC;
        }
        return STEP_OK;

    case ST_CRC:
    default:
        p->raw[p->raw_len++] = b;
        if (b != p->crc) {
            if (p->on_error) {
                p->on_error(p->ctx, AY_PARSE_ERR_CRC);
            }
            return STEP_ERROR;
        }
        p->state = ST_SYNC;
        p->raw_len = 0;
        if (p->on_frame) {
            /* raw[] is not touched again until the callback returns */
            p->on_frame(p->ctx, p->raw[1], &p->raw[3], p->len);
        }
        return STEP_OK;
    }
}

/*
 * Run the parser over replay[0..rn-1], with resync.
 * When a frame is dropped, the bytes after its sync byte are fed again
 * (they may hold the start of a real frame), followed by whatever was still
 * waiting to be replayed. The bytes waiting for replay plus the bytes in
 * raw[] always form a suffix of one earlier raw[] (or of the first replay),
 * and each error drops at least the sync byte. So AY_PROTO_MAX_FRAME bytes
 * of replay space is enough, and the loop always ends.
 */
static void parser_run(ay_parser_t *p, uint8_t *replay, size_t rn)
{
    size_t ri = 0;
    while (ri < rn) {
        uint8_t b = replay[ri++];
        if (parser_step(p, b) == STEP_ERROR) {
            /* new replay = raw[1..raw_len-1] + replay[ri..rn-1] */
            uint8_t tmp[AY_PROTO_MAX_FRAME];
            size_t n = 0;
            for (size_t i = 1; i < p->raw_len; i++) {
                tmp[n++] = p->raw[i];
            }
            for (size_t i = ri; i < rn && n < sizeof(tmp); i++) {
                tmp[n++] = replay[i];
            }
            memcpy(replay, tmp, n);
            rn = n;
            ri = 0;
            p->state = ST_SYNC;
            p->raw_len = 0;
        }
    }
}

void ay_parser_feed(ay_parser_t *p, const uint8_t *data, size_t len)
{
    uint8_t replay[AY_PROTO_MAX_FRAME];
    for (size_t i = 0; i < len; i++) {
        replay[0] = data[i];
        parser_run(p, replay, 1);
    }
}

void ay_parser_flush(ay_parser_t *p)
{
    /* The rescan can itself stop inside another (false) partial frame, so
     * repeat until idle. Each pass drops at least one byte, so this ends. */
    while (p->state != ST_SYNC) {
        uint8_t replay[AY_PROTO_MAX_FRAME];
        size_t n = 0;
        for (size_t i = 1; i < p->raw_len; i++) {
            replay[n++] = p->raw[i];
        }
        if (p->on_error) {
            p->on_error(p->ctx, AY_PARSE_ERR_TRUNC);
        }
        p->state = ST_SYNC;
        p->raw_len = 0;
        parser_run(p, replay, n);
    }
}

/* --------------------------------------------------------------- status */

size_t ay_status_encode(const ay_status_t *st, uint8_t *o)
{
    o[0] = st->proto_version;
    o[1] = st->fw_major;
    o[2] = st->fw_minor;
    o[3] = st->fw_patch;
    ay_put_u32(&o[4], st->sample_rate_hz);
    ay_put_u32(&o[8], st->measured_rate_centihz);
    ay_put_u32(&o[12], st->err_crc);
    ay_put_u32(&o[16], st->err_len);
    ay_put_u32(&o[20], st->err_cmd);
    ay_put_u32(&o[24], st->err_uart);
    ay_put_u32(&o[28], st->err_ring_full);
    ay_put_u32(&o[32], st->err_late);
    ay_put_u32(&o[36], st->err_dac);
    ay_put_u32(&o[40], st->frames_ok);
    ay_put_u16(&o[44], st->ring_fill);
    ay_put_u16(&o[46], st->ring_size);
    ay_put_u32(&o[48], st->clock_hz);
    o[52] = st->chip;
    o[53] = st->stereo;
    o[54] = st->master_volume;
    o[55] = st->flags;
    return AY_STATUS_PAYLOAD_LEN;
}

int ay_status_decode(const uint8_t *o, size_t len, ay_status_t *st)
{
    if (o == NULL || st == NULL || len < AY_STATUS_PAYLOAD_LEN) {
        return -1;
    }
    st->proto_version = o[0];
    st->fw_major = o[1];
    st->fw_minor = o[2];
    st->fw_patch = o[3];
    st->sample_rate_hz = ay_get_u32(&o[4]);
    st->measured_rate_centihz = ay_get_u32(&o[8]);
    st->err_crc = ay_get_u32(&o[12]);
    st->err_len = ay_get_u32(&o[16]);
    st->err_cmd = ay_get_u32(&o[20]);
    st->err_uart = ay_get_u32(&o[24]);
    st->err_ring_full = ay_get_u32(&o[28]);
    st->err_late = ay_get_u32(&o[32]);
    st->err_dac = ay_get_u32(&o[36]);
    st->frames_ok = ay_get_u32(&o[40]);
    st->ring_fill = ay_get_u16(&o[44]);
    st->ring_size = ay_get_u16(&o[46]);
    st->clock_hz = ay_get_u32(&o[48]);
    st->chip = o[52];
    st->stereo = o[53];
    st->master_volume = o[54];
    st->flags = o[55];
    return 0;
}
