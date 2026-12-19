/*
 * End-to-end PC test of the device logic without the drivers:
 *   bytes -> ay_proto parser -> ay_cmd (producer) -> lock-free ring / RESET / CONFIG
 *         -> ay_engine (consumer: scheduling, fades) -> ay_synth -> 8-bit codes
 * Producer and consumer run in one thread here, interleaved the way the two
 * cores interleave them (commands between blocks). The ring's memory
 * ordering is checked by review (see ay_shared.h), not by this test.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ay_cmd.h"
#include "ay_engine.h"
#include "ay_proto.h"
#include "ay_shared.h"

#define SR      44100u
#define BLOCK   128
#define LEAD    2048u
#define RESYNC  4410u

static int g_fail;
#define CHECK(c) do { if (!(c)) { printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); g_fail++; } } while (0)

/* ---- applied-write log via the engine hook ---- */
typedef struct { uint64_t at; uint8_t reg, val; } applied_t;
static applied_t g_log[4096];
static int g_nlog;
static void hook(uint64_t at, uint8_t reg, uint8_t val)
{
    if (g_nlog < (int)(sizeof(g_log) / sizeof(g_log[0]))) {
        g_log[g_nlog++] = (applied_t){at, reg, val};
    }
}
static int find(uint8_t reg, uint8_t val, int from)
{
    for (int i = from; i < g_nlog; i++) {
        if (g_log[i].reg == reg && g_log[i].val == val) {
            return i;
        }
    }
    return -1;
}

/* ---- device side ---- */
static ay_parser_t g_dev;
static uint8_t g_out[BLOCK * 2];

/* host side: collects replies */
static ay_parser_t g_host;
static ay_status_t g_status;
static int g_nstatus;
static void host_frame(void *ctx, uint8_t cmd, const uint8_t *pl, uint8_t len)
{
    (void)ctx;
    if (cmd == AY_CMD_STATUS && ay_status_decode(pl, len, &g_status) == 0) {
        g_nstatus++;
    }
}
static void reply(void *ctx, const uint8_t *frame, size_t len)
{
    (void)ctx;
    ay_parser_feed(&g_host, frame, len);
}

static void send(uint8_t cmd, const uint8_t *pl, size_t len)
{
    uint8_t f[AY_PROTO_MAX_FRAME];
    size_t n = ay_proto_encode(f, sizeof(f), cmd, pl, len);
    if (!n) {
        printf("encode failed\n");
        exit(2);
    }
    ay_parser_feed(&g_dev, f, n);
}
static void write_reg(uint8_t r, uint8_t v)
{
    uint8_t pl[2] = {r, v};
    send(AY_CMD_WRITE_REGS, pl, 2);
}
static void write_at(uint16_t delay, const uint8_t *pairs, size_t npairs)
{
    uint8_t pl[64];
    ay_put_u16(pl, delay);
    memcpy(pl + 2, pairs, npairs * 2);
    send(AY_CMD_WRITE_REGS_AT, pl, 2 + npairs * 2);
}
static void render(int blocks)
{
    for (int i = 0; i < blocks; i++) {
        ay_engine_render(g_out, BLOCK);
    }
}
static unsigned cnt(atomic_uint *c) { return atomic_load(c); }

static void setup(void)
{
    ay_shared_init(1773400, 0, 0, 255);
    ay_engine_cfg_t cfg = {
        .sample_rate = SR, .clock_hz = 1773400, .chip = 0, .stereo = 0, .volume = 255,
        .has_port_b = true, .mono_out = false, .swap_lr = false, .pan_side = 0.1f,
        .out_scale = 127.0f / 1.5f, .fade_ms = 5, .volume_ramp_ms = 10,
        .lead_samples = LEAD, .resync_samples = RESYNC,
    };
    if (!ay_engine_init(&cfg, NULL, NULL)) {
        printf("engine init failed\n");
        exit(2);
    }
    ay_engine_set_apply_hook(hook);
    g_nlog = 0;
    ay_cmd_init(SR, reply, NULL);
    ay_parser_init(&g_dev, ay_cmd_on_frame, ay_cmd_on_error, NULL);
    ay_parser_set_header_check(&g_dev, ay_cmd_header_ok);
    ay_parser_init(&g_host, host_frame, NULL, NULL);
    g_nstatus = 0;
}

/* ------------------------------------------------------------ tests */

static void test_startup(void)
{
    printf("startup: silence is exactly 128, the output fades in from silence\n");
    setup();
    render(10);
    int bad = 0;
    for (int i = 0; i < BLOCK * 2; i++) {
        bad += g_out[i] != 128;
    }
    CHECK(bad == 0);
    const ay_synth_t *s = ay_engine_synth();
    CHECK(s->regs[7] == 0xFF);
}

static void test_untimed(void)
{
    printf("WRITE_REGS: applied at the first sample of the next block, in order, masked\n");
    setup();
    render(3);
    uint64_t pos = ay_engine_position();
    uint8_t pl[8] = {0, 0xFC, 1, 0xFF, 8, 0xFF, 7, 0x3E};     /* R1, R8 out of range: masked */
    send(AY_CMD_WRITE_REGS, pl, 8);
    render(1);
    CHECK(g_nlog == 4);
    CHECK(g_log[0].at == pos && g_log[3].at == pos);
    CHECK(g_log[0].reg == 0 && g_log[1].reg == 1 && g_log[2].reg == 8 && g_log[3].reg == 7);
    const ay_synth_t *s = ay_engine_synth();
    CHECK(s->regs[1] == 0x0F && s->regs[8] == 0x1F && s->regs[0] == 0xFC);

    printf("invalid register number: whole command rejected (err_cmd)\n");
    unsigned before = cnt(&g_ay.err_cmd);
    uint8_t bad[4] = {2, 1, 16, 1};
    send(AY_CMD_WRITE_REGS, bad, 4);
    render(1);
    CHECK(cnt(&g_ay.err_cmd) == before + 1);
    CHECK(s->regs[2] == 0);

    printf("tone actually sounds after the writes\n");
    write_reg(1, 0);                /* period 0xFC: ~440 Hz */
    write_reg(8, 15);               /* fixed volume (bit 4 = envelope was set above) */
    render(20);
    int nz = 0;
    for (int i = 0; i < BLOCK * 2; i++) {
        nz += g_out[i] != 128;
    }
    CHECK(nz > BLOCK);
}

static void test_frame_r13(void)
{
    printf("FRAME: R13 written only when flagged; same R13 value is never deduplicated\n");
    setup();
    uint8_t fr[15] = {1, 0, 2, 0, 3, 0, 4, 0x38, 15, 0x10, 0x10, 0x00, 0x02, 0x0E, 0};
    send(AY_CMD_FRAME, fr, 15);
    render(1);
    CHECK(g_nlog == 13 && find(13, 0x0E, 0) < 0);
    fr[14] = AY_FRAME_FLAG_R13;
    send(AY_CMD_FRAME, fr, 15);
    render(1);
    send(AY_CMD_FRAME, fr, 15);
    render(1);
    int a = find(13, 0x0E, 0);
    int b = a >= 0 ? find(13, 0x0E, a + 1) : -1;
    CHECK(a >= 0 && b > a);
    CHECK(g_nlog == 13 + 14 + 14);
    /* the envelope restarts on every flagged write: shape 0x0D rises 0 -> 31, then holds */
    const ay_synth_t *s = ay_engine_synth();
    fr[13] = 0x0D;
    send(AY_CMD_FRAME, fr, 15);
    render(40);
    int env_before = s->ay.envelope;
    send(AY_CMD_FRAME, fr, 15);
    render(1);
    printf("  envelope before rewrite %d, right after %d\n", env_before, s->ay.envelope);
    CHECK(env_before == 31 && s->ay.envelope < 8);
}

static void test_timed(void)
{
    printf("WRITE_REGS_AT: anchor = block start + lead, then an exact delta timeline\n");
    setup();
    render(5);
    uint64_t block = ay_engine_position();
    uint8_t p1[4] = {8, 1, 9, 2};
    uint8_t p2[2] = {8, 3};
    uint8_t p3[2] = {8, 4};
    write_at(100, p1, 2);           /* both pairs at anchor+100 */
    write_at(882, p2, 1);           /* +882 */
    write_at(0, p3, 1);             /* same sample as the previous one */
    uint8_t nop[1];
    write_at(1000, nop, 0);         /* timeline advance only */
    uint8_t p4[2] = {8, 5};
    write_at(1, p4, 1);
    render(60);                     /* 7680 samples */
    uint64_t t0 = block + LEAD + 100;
    int i1 = find(8, 1, 0), i2 = find(9, 2, 0), i3 = find(8, 3, 0), i4 = find(8, 4, 0), i5 = find(8, 5, 0);
    CHECK(i1 >= 0 && g_log[i1].at == t0);
    CHECK(i2 >= 0 && g_log[i2].at == t0);
    CHECK(i3 >= 0 && g_log[i3].at == t0 + 882);
    CHECK(i4 >= 0 && g_log[i4].at == t0 + 882);
    CHECK(i5 >= 0 && g_log[i5].at == t0 + 882 + 1000 + 1);
    CHECK(i4 > i3);                 /* order kept at equal time */
    CHECK(cnt(&g_ay.err_late) == 0);
    if (i1 >= 0 && i5 >= 0) {
        printf("  applied at %llu, %llu, %llu (block start %llu, lead %u)\n",
               (unsigned long long)g_log[i1].at, (unsigned long long)g_log[i3].at,
               (unsigned long long)g_log[i5].at, (unsigned long long)block, LEAD);
    }

    printf("untimed write queued behind a future timed write waits for it (order kept)\n");
    uint8_t p6[2] = {10, 7};
    write_at(5000, p6, 1);
    write_reg(10, 9);
    render(2);
    CHECK(find(10, 9, 0) < 0);
    render(60);
    int a = find(10, 7, 0), b = find(10, 9, 0);
    CHECK(a >= 0 && b > a && g_log[b].at == g_log[a].at);

    printf("late timed write: applied at once, counted; re-anchored if very late\n");
    /* the host falls behind: the timeline is now in the past */
    render(200);
    uint64_t now = ay_engine_position();
    uint8_t p7[2] = {8, 11};
    write_at(10, p7, 1);
    render(1);
    int c = find(8, 11, 0);
    CHECK(c >= 0 && g_log[c].at == now);
    CHECK(cnt(&g_ay.err_late) == 1);
    /* the late gap was > RESYNC, so the timeline restarts at now + lead */
    uint8_t p8[2] = {8, 12};
    write_at(50, p8, 1);
    render(30);
    int d = find(8, 12, 0);
    CHECK(d >= 0 && g_log[d].at == now + LEAD + 50);
    CHECK(cnt(&g_ay.err_late) == 1);
}

static void test_reset(void)
{
    printf("RESET: drops queued events (incl. future timed ones), resets regs and timeline\n");
    setup();
    render(2);
    write_reg(0, 0x55);
    render(1);
    uint8_t fut[2] = {8, 13};
    write_at(30000, fut, 1);        /* far in the future */
    write_reg(1, 0x05);             /* stuck behind it */
    send(AY_CMD_RESET, NULL, 0);
    write_reg(2, 0x77);             /* after the reset: must survive */
    uint8_t t1[2] = {3, 0x02};
    write_at(10, t1, 1);            /* new timeline after the reset */
    uint64_t reset_block = ay_engine_position();
    render(400);
    const ay_synth_t *s = ay_engine_synth();
    CHECK(find(8, 13, 0) < 0);
    CHECK(find(1, 0x05, 0) < 0);
    CHECK(s->regs[0] == 0);         /* reset */
    CHECK(s->regs[7] == 0xFF);
    CHECK(s->regs[2] == 0x77);      /* post-reset write applied */
    int i = find(3, 0x02, 0);
    CHECK(i >= 0 && g_log[i].at >= reset_block + LEAD + 10 && g_log[i].at < reset_block + LEAD + 10 + 2 * BLOCK);
    CHECK(ay_ring_fill() == 0);

    printf("two RESETs in a row, and RESET with an empty ring\n");
    send(AY_CMD_RESET, NULL, 0);
    send(AY_CMD_RESET, NULL, 0);
    write_reg(4, 0x44);
    render(10);
    CHECK(s->regs[4] == 0x44);
    send(AY_CMD_RESET, NULL, 0);
    render(10);
    CHECK(s->regs[4] == 0);
}

static void test_ring_full(void)
{
    printf("ring full: whole commands dropped and counted, nothing half-applied\n");
    setup();
    /* ring is 64 events here; each FRAME is 14 events -> 4 fit, the 5th is dropped */
    uint8_t fr[15] = {0};
    fr[14] = AY_FRAME_FLAG_R13;
    for (int k = 0; k < 5; k++) {
        fr[0] = (uint8_t)(k + 1);
        send(AY_CMD_FRAME, fr, 15);
    }
    CHECK(cnt(&g_ay.err_ring_full) == 1);
    CHECK(ay_ring_fill() == 56);
    render(1);
    CHECK(g_nlog == 56);
    CHECK(find(0, 5, 0) < 0);
    CHECK(ay_ring_fill() == 0);
    /* wraparound: keep going for many rounds */
    for (int k = 0; k < 200; k++) {
        fr[0] = (uint8_t)k;
        send(AY_CMD_FRAME, fr, 15);
        render(1);
    }
    CHECK(cnt(&g_ay.err_ring_full) == 1);
    CHECK(ay_engine_synth()->regs[0] == 199);
}

static void test_config_ping(void)
{
    printf("CONFIG: validated; clock/chip/stereo applied after a fade, volume ramps\n");
    setup();
    uint8_t c[7];
    ay_put_u32(c, 2000000);
    c[4] = AY_CHIP_YM;
    c[5] = AY_STEREO_ACB;
    c[6] = 100;
    send(AY_CMD_CONFIG, c, 7);
    render(10);
    const ay_synth_t *s = ay_engine_synth();
    CHECK(s->clock_hz == 2000000 && s->chip == AY_CHIP_YM && s->stereo == AY_STEREO_ACB);

    unsigned before = cnt(&g_ay.err_cmd);
    ay_put_u32(c, 3000000);             /* too high for 44.1 kHz */
    send(AY_CMD_CONFIG, c, 7);
    ay_put_u32(c, 1773400);
    c[4] = 2;                           /* bad chip */
    send(AY_CMD_CONFIG, c, 7);
    render(10);
    CHECK(cnt(&g_ay.err_cmd) == before + 2);
    CHECK(s->clock_hz == 2000000);

    printf("PING: status reply, little-endian, matches the device state\n");
    send(AY_CMD_PING, NULL, 0);
    CHECK(g_nstatus == 1);
    CHECK(g_status.sample_rate_hz == SR);
    CHECK(g_status.clock_hz == 2000000);
    CHECK(g_status.chip == AY_CHIP_YM && g_status.stereo == AY_STEREO_ACB && g_status.master_volume == 100);
    CHECK(g_status.err_cmd == before + 2);
    CHECK(g_status.ring_size == CONFIG_AY_RING_EVENTS);
    CHECK(g_status.fw_major == AY_FW_VERSION_MAJOR && g_status.proto_version == AY_PROTO_VERSION);
    CHECK(g_status.flags & AY_STATUS_FLAG_NOISE_SHAPE);
}

static void test_volume_ramp(void)
{
    printf("master volume: no step, ramps over ~10 ms\n");
    setup();
    write_reg(0, 50);
    write_reg(7, 0x3E);
    write_reg(8, 15);
    render(100);
    uint8_t c[7];
    ay_put_u32(c, 1773400);
    c[4] = 0;
    c[5] = 0;
    c[6] = 0;                           /* volume 0 */
    send(AY_CMD_CONFIG, c, 7);
    int maxdev_first = 0, maxdev_late = 0;
    for (int b = 0; b < 12; b++) {
        render(1);
        for (int i = 0; i < BLOCK * 2; i += 2) {
            int d = abs((int)g_out[i] - 128);
            if (b == 0 && d > maxdev_first) maxdev_first = d;
            if (b == 11 && d > maxdev_late) maxdev_late = d;
        }
    }
    printf("  peak deviation: first block %d, after ~35 ms %d\n", maxdev_first, maxdev_late);
    CHECK(maxdev_first > 10);           /* not an instant step */
    CHECK(maxdev_late <= 1);
}

static void test_mute(void)
{
    printf("mute (shutdown path) fades to exact 128\n");
    setup();
    write_reg(0, 50);
    write_reg(7, 0x3E);
    write_reg(8, 15);
    render(50);
    ay_engine_request_mute();
    render(4);
    CHECK(ay_engine_muted());
    int bad = 0;
    for (int i = 0; i < BLOCK * 2; i++) {
        bad += g_out[i] != 128;
    }
    CHECK(bad == 0);
}

int main(void)
{
    test_startup();
    test_untimed();
    test_frame_r13();
    test_timed();
    test_reset();
    test_ring_full();
    test_config_ping();
    test_volume_ramp();
    test_mute();
    printf(g_fail ? "\n%d check(s) FAILED\n" : "\nall engine tests passed\n", g_fail);
    return g_fail ? 1 : 0;
}
