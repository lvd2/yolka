/*
 * ay_cmd.c: see ay_cmd.h. Runs in the UART task (core 0) only.
 */
#include "ay_cmd.h"

#include "ay_shared.h"
#include "ay_synth.h"

static uint32_t s_sample_rate;
static ay_cmd_reply_fn_t s_reply;
static void *s_reply_ctx;

void ay_cmd_init(uint32_t sample_rate, ay_cmd_reply_fn_t reply, void *reply_ctx)
{
    s_sample_rate = sample_rate;
    s_reply = reply;
    s_reply_ctx = reply_ctx;
}

void ay_cmd_build_status(ay_status_t *st)
{
    uint32_t packed = atomic_load_explicit(&g_ay.active_packed, memory_order_relaxed);
    *st = (ay_status_t){
        .proto_version = AY_PROTO_VERSION,
        .fw_major = AY_FW_VERSION_MAJOR,
        .fw_minor = AY_FW_VERSION_MINOR,
        .fw_patch = AY_FW_VERSION_PATCH,
        .sample_rate_hz = s_sample_rate,
        .measured_rate_centihz = atomic_load_explicit(&g_ay.measured_rate_centihz, memory_order_relaxed),
        .err_crc = atomic_load_explicit(&g_ay.err_crc, memory_order_relaxed),
        .err_len = atomic_load_explicit(&g_ay.err_len, memory_order_relaxed),
        .err_cmd = atomic_load_explicit(&g_ay.err_cmd, memory_order_relaxed),
        .err_uart = atomic_load_explicit(&g_ay.err_uart, memory_order_relaxed),
        .err_ring_full = atomic_load_explicit(&g_ay.err_ring_full, memory_order_relaxed),
        .err_late = atomic_load_explicit(&g_ay.err_late, memory_order_relaxed),
        .err_dac = atomic_load_explicit(&g_ay.err_dac, memory_order_relaxed),
        .frames_ok = atomic_load_explicit(&g_ay.frames_ok, memory_order_relaxed),
        .ring_fill = (uint16_t)ay_ring_fill(),
        .ring_size = (uint16_t)(AY_RING_SIZE > 0xFFFFu ? 0xFFFFu : AY_RING_SIZE),
        .clock_hz = atomic_load_explicit(&g_ay.active_clock, memory_order_relaxed),
        .chip = (uint8_t)(packed & 0xFFu),
        .stereo = (uint8_t)((packed >> 8) & 0xFFu),
        .master_volume = (uint8_t)((packed >> 16) & 0xFFu),
        .flags = 0,
    };
#if CONFIG_AY_DAC_MONO
    st->flags |= AY_STATUS_FLAG_DAC_MONO;
#endif
#if CONFIG_AY_PACKAGE_8912
    st->flags |= AY_STATUS_FLAG_AY8912;
#endif
#if CONFIG_AY_QUANTIZE_NOISE_SHAPING
    st->flags |= AY_STATUS_FLAG_NOISE_SHAPE;
#elif CONFIG_AY_QUANTIZE_TPDF
    st->flags |= AY_STATUS_FLAG_TPDF;
#endif
}

static void send_status(void)
{
    ay_status_t st;
    uint8_t pl[AY_STATUS_PAYLOAD_LEN];
    uint8_t frame[AY_PROTO_MAX_FRAME];
    ay_cmd_build_status(&st);
    ay_status_encode(&st, pl);
    size_t n = ay_proto_encode(frame, sizeof(frame), AY_CMD_STATUS, pl, sizeof(pl));
    if (n && s_reply) {
        s_reply(s_reply_ctx, frame, n);
    }
}

static int pairs_valid(const uint8_t *pairs, unsigned n)
{
    for (unsigned i = 0; i < n; i++) {
        if (pairs[2 * i] > 15) {
            return 0;
        }
    }
    return 1;
}

static void push(const ay_event_t *ev, unsigned n)
{
    if (n && !ay_ring_push(ev, n)) {
        ay_count(&g_ay.err_ring_full);      /* the whole command is dropped, never half of it */
    }
}

void ay_cmd_on_frame(void *ctx, uint8_t cmd, const uint8_t *pl, uint8_t len)
{
    (void)ctx;
    ay_event_t ev[AY_WRITE_REGS_MAX_PAIRS];     /* 32 x 8 bytes, the largest command */
    ay_count(&g_ay.frames_ok);

    switch (cmd) {
    case AY_CMD_WRITE_REGS: {
        unsigned n = len / 2u;
        if (!pairs_valid(pl, n)) {
            ay_count(&g_ay.err_cmd);
            return;
        }
        for (unsigned i = 0; i < n; i++) {
            ev[i] = (ay_event_t){ .type = AY_EV_REG, .reg = pl[2 * i], .val = pl[2 * i + 1], .flags = 0, .delta = 0 };
        }
        push(ev, n);
        break;
    }

    case AY_CMD_WRITE_REGS_AT: {
        if (len < 2) {
            ay_count(&g_ay.err_cmd);
            return;
        }
        uint16_t delay = ay_get_u16(pl);        /* little-endian */
        const uint8_t *pairs = pl + 2;
        unsigned n = (len - 2u) / 2u;
        if (!pairs_valid(pairs, n)) {
            ay_count(&g_ay.err_cmd);
            return;
        }
        if (n == 0) {
            /* no registers: only advance the timeline */
            ev[0] = (ay_event_t){ .type = AY_EV_NOP, .reg = 0, .val = 0, .flags = AY_EVF_TIMED, .delta = delay };
            n = 1;
        } else {
            for (unsigned i = 0; i < n; i++) {
                ev[i] = (ay_event_t){
                    .type = AY_EV_REG, .reg = pairs[2 * i], .val = pairs[2 * i + 1],
                    .flags = AY_EVF_TIMED,
                    .delta = (i == 0) ? delay : 0u,     /* all pairs of one command share a time */
                };
            }
        }
        push(ev, n);
        break;
    }

    case AY_CMD_FRAME: {
        if (len != AY_FRAME_PAYLOAD_LEN) {
            ay_count(&g_ay.err_cmd);
            return;
        }
        /* R0..R12 always; R13 only if flagged, because an R13 write restarts the envelope */
        unsigned n = 0;
        for (unsigned r = 0; r < 13; r++) {
            ev[n++] = (ay_event_t){ .type = AY_EV_REG, .reg = (uint8_t)r, .val = pl[r], .flags = 0, .delta = 0 };
        }
        if (pl[14] & AY_FRAME_FLAG_R13) {
            ev[n++] = (ay_event_t){ .type = AY_EV_REG, .reg = 13, .val = pl[13], .flags = 0, .delta = 0 };
        }
        push(ev, n);
        break;
    }

    case AY_CMD_RESET:
        ay_post_reset();
        break;

    case AY_CMD_CONFIG: {
        if (len != AY_CONFIG_PAYLOAD_LEN) {
            ay_count(&g_ay.err_cmd);
            return;
        }
        uint32_t clock = ay_get_u32(pl);        /* little-endian */
        uint8_t chip = pl[4], stereo = pl[5], volume = pl[6];
        if (chip > AY_CHIP_YM || stereo > AY_STEREO_MONO || !ay_synth_clock_ok(s_sample_rate, clock)) {
            ay_count(&g_ay.err_cmd);
            return;
        }
        ay_post_config(clock, chip, stereo, volume);
        break;
    }

    case AY_CMD_PING:
        send_status();
        break;

    default:
        ay_count(&g_ay.err_cmd);                /* unreachable with the header check installed */
        break;
    }
}

void ay_cmd_on_error(void *ctx, ay_parse_err_t err)
{
    (void)ctx;
    if (err == AY_PARSE_ERR_CRC) {
        ay_count(&g_ay.err_crc);
    } else {
        ay_count(&g_ay.err_len);                /* impossible LEN / bad header / truncated frame */
    }
}

int ay_cmd_header_ok(void *ctx, uint8_t cmd, uint8_t len)
{
    (void)ctx;
    return ay_proto_device_header_ok(cmd, len);
}
