/*
 * PC unit tests for ay_proto (build with gcc, see Makefile).
 * Covers: CRC vector, encode/decode, resync on junk, bad CRC, impossible LEN,
 * max length (64) and LEN 65, frames split into arbitrary chunks, a good
 * frame hidden inside a corrupted one, and the status codec.
 */
#include "ay_proto.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_fail;
#define CHECK(cond) do { \
    if (!(cond)) { printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); g_fail++; } \
} while (0)

/* ---- capture harness ---- */
#define MAX_CAPTURE 64
typedef struct {
    uint8_t cmd;
    uint8_t len;
    uint8_t payload[AY_PROTO_MAX_PAYLOAD];
} frame_t;

typedef struct {
    frame_t frames[MAX_CAPTURE];
    int n_frames;
    int n_crc;
    int n_len;
    int n_trunc;
} capture_t;

static void on_frame(void *ctx, uint8_t cmd, const uint8_t *payload, uint8_t len)
{
    capture_t *c = ctx;
    if (c->n_frames < MAX_CAPTURE) {
        frame_t *f = &c->frames[c->n_frames];
        f->cmd = cmd;
        f->len = len;
        memcpy(f->payload, payload, len);
    }
    c->n_frames++;
}

static void on_error(void *ctx, ay_parse_err_t err)
{
    capture_t *c = ctx;
    if (err == AY_PARSE_ERR_CRC) {
        c->n_crc++;
    } else if (err == AY_PARSE_ERR_LEN) {
        c->n_len++;
    } else if (err == AY_PARSE_ERR_TRUNC) {
        c->n_trunc++;
    }
}

static int header_ok(void *ctx, uint8_t cmd, uint8_t len)
{
    (void)ctx;
    return ay_proto_device_header_ok(cmd, len);
}

static ay_parser_t g_p;
static capture_t g_c;

static void reset_all(void)
{
    memset(&g_c, 0, sizeof(g_c));
    ay_parser_init(&g_p, on_frame, on_error, &g_c);
}

static size_t make(uint8_t *out, uint8_t cmd, const uint8_t *pl, size_t len)
{
    size_t n = ay_proto_encode(out, AY_PROTO_MAX_FRAME, cmd, pl, len);
    if (n == 0) {
        printf("  encode failed\n");
        exit(2);
    }
    return n;
}

/* ---- tests ---- */

static void test_crc(void)
{
    printf("crc8 check value\n");
    CHECK(ay_crc8(0, (const uint8_t *)"123456789", 9) == 0xF4);
    CHECK(ay_crc8(0, NULL, 0) == 0x00);
}

static void test_encode(void)
{
    printf("encode layout and limits\n");
    uint8_t out[AY_PROTO_MAX_FRAME + 8];
    uint8_t pl[2] = {7, 0x3E};
    size_t n = ay_proto_encode(out, sizeof(out), AY_CMD_WRITE_REGS, pl, 2);
    CHECK(n == 6);
    CHECK(out[0] == 0xAA && out[1] == 0x01 && out[2] == 2 && out[3] == 7 && out[4] == 0x3E);
    uint8_t body[4] = {0x01, 0x02, 7, 0x3E};
    CHECK(out[5] == ay_crc8(0, body, 4));

    uint8_t big[AY_PROTO_MAX_PAYLOAD + 1] = {0};
    CHECK(ay_proto_encode(out, sizeof(out), 1, big, AY_PROTO_MAX_PAYLOAD) == AY_PROTO_MAX_FRAME);
    CHECK(ay_proto_encode(out, sizeof(out), 1, big, AY_PROTO_MAX_PAYLOAD + 1) == 0);
    CHECK(ay_proto_encode(out, 5, 1, pl, 2) == 0);   /* buffer too small */
    CHECK(ay_proto_encode(out, sizeof(out), AY_CMD_PING, NULL, 0) == 4);
}

static void test_simple(void)
{
    printf("single frames, zero-length frame\n");
    reset_all();
    uint8_t f[AY_PROTO_MAX_FRAME];
    uint8_t pl[4] = {0, 0xFE, 1, 0x00};
    size_t n = make(f, AY_CMD_WRITE_REGS, pl, 4);
    ay_parser_feed(&g_p, f, n);
    n = make(f, AY_CMD_PING, NULL, 0);
    ay_parser_feed(&g_p, f, n);
    CHECK(g_c.n_frames == 2);
    CHECK(g_c.frames[0].cmd == AY_CMD_WRITE_REGS && g_c.frames[0].len == 4);
    CHECK(memcmp(g_c.frames[0].payload, pl, 4) == 0);
    CHECK(g_c.frames[1].cmd == AY_CMD_PING && g_c.frames[1].len == 0);
    CHECK(g_c.n_crc == 0 && g_c.n_len == 0);
}

static void test_junk_resync(void)
{
    printf("resync after leading junk\n");
    reset_all();
    uint8_t buf[256];
    size_t n = 0;
    const uint8_t junk[] = {0x00, 0x55, 0x13, 0xFF, 0x01, 0x02};
    memcpy(buf, junk, sizeof(junk));
    n += sizeof(junk);
    uint8_t pl[2] = {8, 15};
    n += make(&buf[n], AY_CMD_WRITE_REGS, pl, 2);
    ay_parser_feed(&g_p, buf, n);
    CHECK(g_c.n_frames == 1);
    CHECK(g_c.frames[0].payload[0] == 8 && g_c.frames[0].payload[1] == 15);
    CHECK(g_p.skipped == sizeof(junk));
}

static void test_bad_crc(void)
{
    printf("bad CRC is dropped, next frame still parsed\n");
    reset_all();
    uint8_t buf[256];
    size_t n = 0;
    uint8_t pl[2] = {1, 2};
    size_t a = make(&buf[n], AY_CMD_WRITE_REGS, pl, 2);
    buf[n + a - 1] ^= 0x5A;     /* corrupt CRC */
    n += a;
    uint8_t pl2[2] = {3, 4};
    n += make(&buf[n], AY_CMD_WRITE_REGS, pl2, 2);
    ay_parser_feed(&g_p, buf, n);
    CHECK(g_c.n_crc == 1);
    CHECK(g_c.n_frames == 1);
    CHECK(g_c.frames[0].payload[0] == 3 && g_c.frames[0].payload[1] == 4);

    printf("corrupted payload byte\n");
    reset_all();
    n = make(buf, AY_CMD_WRITE_REGS, pl, 2);
    buf[3] ^= 0x01;
    ay_parser_feed(&g_p, buf, n);
    CHECK(g_c.n_crc == 1 && g_c.n_frames == 0);
}

static void test_len(void)
{
    printf("max length 64 accepted, LEN 65 rejected and resynced\n");
    reset_all();
    uint8_t buf[512];
    uint8_t pl[AY_PROTO_MAX_PAYLOAD];
    for (unsigned i = 0; i < sizeof(pl); i++) {
        pl[i] = (uint8_t)(i * 7 + 1);
    }
    size_t n = make(buf, AY_CMD_WRITE_REGS, pl, AY_PROTO_MAX_PAYLOAD);
    ay_parser_feed(&g_p, buf, n);
    CHECK(g_c.n_frames == 1 && g_c.frames[0].len == 64);
    CHECK(memcmp(g_c.frames[0].payload, pl, 64) == 0);

    reset_all();
    n = 0;
    buf[n++] = 0xAA;
    buf[n++] = AY_CMD_WRITE_REGS;
    buf[n++] = 65;                      /* impossible */
    uint8_t pl2[2] = {9, 9};
    n += make(&buf[n], AY_CMD_WRITE_REGS, pl2, 2);
    ay_parser_feed(&g_p, buf, n);
    CHECK(g_c.n_len == 1);
    CHECK(g_c.n_frames == 1 && g_c.frames[0].payload[0] == 9);

    printf("LEN byte equal to 0xAA\n");
    reset_all();
    n = 0;
    buf[n++] = 0xAA;
    buf[n++] = 0xAA;    /* cmd = 0xAA */
    buf[n++] = 0xAA;    /* len = 170 -> impossible */
    n += make(&buf[n], AY_CMD_PING, NULL, 0);
    ay_parser_feed(&g_p, buf, n);
    /* Without a header check the PING is hidden behind a false sync whose
     * LEN looks valid: it is not lost, it comes out when the line goes idle. */
    CHECK(g_c.n_frames == 0);
    ay_parser_flush(&g_p);
    CHECK(g_c.n_frames == 1 && g_c.frames[0].cmd == AY_CMD_PING);
    CHECK(g_c.n_len >= 1 && g_c.n_trunc >= 1);

    printf("same, with the device header check: found without waiting\n");
    reset_all();
    ay_parser_set_header_check(&g_p, header_ok);
    ay_parser_feed(&g_p, buf, n);
    CHECK(g_c.n_frames == 1 && g_c.frames[0].cmd == AY_CMD_PING);
    ay_parser_flush(&g_p);
    CHECK(g_c.n_frames == 1 && g_c.n_trunc == 0);
}

static void test_header_check(void)
{
    printf("header check rejects unknown CMD and wrong LEN\n");
    reset_all();
    ay_parser_set_header_check(&g_p, header_ok);
    uint8_t buf[256];
    size_t n = 0;
    uint8_t pl[3] = {1, 2, 3};
    n += make(&buf[n], 0x07, NULL, 0);                  /* unknown command */
    n += make(&buf[n], AY_CMD_WRITE_REGS, pl, 3);       /* odd length */
    n += make(&buf[n], AY_CMD_PING, pl, 1);             /* PING with payload */
    n += make(&buf[n], AY_CMD_RESET, NULL, 0);          /* good */
    ay_parser_feed(&g_p, buf, n);
    CHECK(g_c.n_len == 3);
    CHECK(g_c.n_frames == 1 && g_c.frames[0].cmd == AY_CMD_RESET);
    CHECK(ay_proto_device_header_ok(AY_CMD_WRITE_REGS, 0));
    CHECK(!ay_proto_device_header_ok(AY_CMD_WRITE_REGS_AT, 0));
    CHECK(ay_proto_device_header_ok(AY_CMD_WRITE_REGS_AT, 2));
    CHECK(ay_proto_device_header_ok(AY_CMD_WRITE_REGS_AT, 64));
    CHECK(ay_proto_device_header_ok(AY_CMD_FRAME, 15));
    CHECK(!ay_proto_device_header_ok(AY_CMD_FRAME, 14));
    CHECK(ay_proto_device_header_ok(AY_CMD_CONFIG, 7));
}

static void test_split(void)
{
    printf("frames split into every chunk size 1..N\n");
    uint8_t stream[1024];
    size_t n = 0;
    uint8_t pl64[64];
    for (int i = 0; i < 64; i++) {
        pl64[i] = (uint8_t)(0xAA ^ i);   /* plenty of 0xAA-like bytes in payload */
    }
    pl64[5] = 0xAA;
    pl64[6] = 0xAA;
    uint8_t fr[15] = {1, 2, 3, 4, 5, 6, 7, 0x38, 15, 15, 0x10, 0x34, 0x12, 0x0E, 1};
    uint8_t cfg[7];
    ay_put_u32(cfg, 1773400);
    cfg[4] = 0;
    cfg[5] = 0;
    cfg[6] = 200;
    n += make(&stream[n], AY_CMD_WRITE_REGS, pl64, 64);
    n += make(&stream[n], AY_CMD_FRAME, fr, 15);
    n += make(&stream[n], AY_CMD_PING, NULL, 0);
    n += make(&stream[n], AY_CMD_CONFIG, cfg, 7);
    n += make(&stream[n], AY_CMD_RESET, NULL, 0);

    for (size_t chunk = 1; chunk <= n; chunk++) {
        reset_all();
        for (size_t off = 0; off < n; off += chunk) {
            size_t m = (n - off < chunk) ? n - off : chunk;
            ay_parser_feed(&g_p, &stream[off], m);
        }
        int ok = g_c.n_frames == 5 && g_c.n_crc == 0 && g_c.n_len == 0 &&
                 g_c.frames[0].len == 64 && memcmp(g_c.frames[0].payload, pl64, 64) == 0 &&
                 g_c.frames[1].cmd == AY_CMD_FRAME && memcmp(g_c.frames[1].payload, fr, 15) == 0 &&
                 g_c.frames[2].cmd == AY_CMD_PING &&
                 g_c.frames[3].cmd == AY_CMD_CONFIG && ay_get_u32(g_c.frames[3].payload) == 1773400 &&
                 g_c.frames[4].cmd == AY_CMD_RESET;
        if (!ok) {
            printf("  chunk=%zu failed (frames=%d crc=%d len=%d)\n", chunk, g_c.n_frames, g_c.n_crc, g_c.n_len);
            g_fail++;
            break;
        }
    }
}

static void test_truncated_then_good(void)
{
    printf("truncated frame followed by a good frame (good frame hidden in the bad one)\n");
    reset_all();
    uint8_t buf[256];
    size_t n = 0;
    uint8_t pl[10] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9};
    size_t a = make(&buf[n], AY_CMD_WRITE_REGS, pl, 10);
    n += 5;     /* keep only the first 5 bytes: header + 2 payload bytes */
    (void)a;
    uint8_t pl2[2] = {13, 0x0E};
    n += make(&buf[n], AY_CMD_WRITE_REGS, pl2, 2);
    uint8_t pl3[2] = {12, 0x01};
    n += make(&buf[n], AY_CMD_WRITE_REGS, pl3, 2);
    ay_parser_feed(&g_p, buf, n);
    /* The truncated frame swallows the following bytes as payload, fails CRC,
     * and the rescan must recover both good frames. */
    CHECK(g_c.n_crc >= 1);
    CHECK(g_c.n_frames == 2);
    CHECK(g_c.frames[0].payload[0] == 13 && g_c.frames[0].payload[1] == 0x0E);
    CHECK(g_c.frames[1].payload[0] == 12 && g_c.frames[1].payload[1] == 0x01);
}

static int random_rounds(int use_header_check, int use_flush)
{
    srand(12345);
    int lost = 0;
    for (int round = 0; round < 2000; round++) {
        reset_all();
        if (use_header_check) {
            ay_parser_set_header_check(&g_p, header_ok);
        }
        uint8_t buf[512];
        size_t n = 0;
        size_t junk = (size_t)(rand() % 40);
        for (size_t i = 0; i < junk; i++) {
            buf[n++] = (rand() % 4 == 0) ? 0xAA : (uint8_t)rand();   /* lots of false syncs */
        }
        uint8_t pl[16];
        size_t pl_len = (size_t)(rand() % 8) * 2;
        for (size_t i = 0; i < pl_len; i++) {
            pl[i] = (uint8_t)rand();
        }
        n += make(&buf[n], AY_CMD_WRITE_REGS, pl, pl_len);
        n += make(&buf[n], AY_CMD_PING, NULL, 0);
        ay_parser_feed(&g_p, buf, n);
        if (use_flush) {
            ay_parser_flush(&g_p);
        }
        /* Junk can, rarely, form a valid-looking frame of its own (1/256 CRC
         * chance), so look for the two real frames anywhere in the output. */
        int found = 0;
        for (int i = 0; i + 1 < g_c.n_frames && i + 1 < MAX_CAPTURE; i++) {
            if (g_c.frames[i].cmd == AY_CMD_WRITE_REGS && g_c.frames[i].len == pl_len &&
                memcmp(g_c.frames[i].payload, pl, pl_len) == 0 &&
                g_c.frames[i + 1].cmd == AY_CMD_PING) {
                found = 1;
            }
        }
        if (!found) {
            lost++;
        }
    }
    return lost;
}

static void test_random_noise(void)
{
    printf("random junk (25%% 0xAA) before two good frames, 2000 rounds each\n");
    int a = random_rounds(0, 0);
    int b = random_rounds(0, 1);
    int c = random_rounds(1, 0);
    int d = random_rounds(1, 1);
    printf("  frames not yet delivered: plain %d, +flush %d, +header check %d, +both %d\n", a, b, c, d);
    /* Without flush, a false sync with a plausible LEN can hold the good
     * frames until more bytes arrive; flush (on idle) delivers them. The few
     * left in the plain+flush case are false frames whose random CRC matched
     * (1/256) while overlapping the real ones: inherent to an 8-bit CRC. The
     * device uses the header check, which removes nearly all of them. */
    CHECK(b <= 6);
    CHECK(d == 0);
    CHECK(c <= a);
}

static void test_reset(void)
{
    printf("parser reset drops a partial frame\n");
    reset_all();
    uint8_t buf[64];
    uint8_t pl[2] = {1, 1};
    size_t n = make(buf, AY_CMD_WRITE_REGS, pl, 2);
    ay_parser_feed(&g_p, buf, 3);
    ay_parser_reset(&g_p);
    n = make(buf, AY_CMD_PING, NULL, 0);
    ay_parser_feed(&g_p, buf, n);
    CHECK(g_c.n_frames == 1 && g_c.frames[0].cmd == AY_CMD_PING);
}

static void test_status(void)
{
    printf("status encode/decode round trip, framed reply\n");
    ay_status_t a = {
        .proto_version = AY_PROTO_VERSION, .fw_major = 1, .fw_minor = 2, .fw_patch = 3,
        .sample_rate_hz = 44100, .measured_rate_centihz = 4410012,
        .err_crc = 1, .err_len = 2, .err_cmd = 3, .err_uart = 4, .err_ring_full = 5,
        .err_late = 6, .err_dac = 7, .frames_ok = 0x12345678,
        .ring_fill = 17, .ring_size = 1024, .clock_hz = 1773400,
        .chip = 1, .stereo = 2, .master_volume = 200, .flags = 5,
    };
    uint8_t pl[AY_STATUS_PAYLOAD_LEN];
    CHECK(ay_status_encode(&a, pl) == AY_STATUS_PAYLOAD_LEN);
    CHECK(AY_STATUS_PAYLOAD_LEN <= AY_PROTO_MAX_PAYLOAD);
    CHECK(pl[4] == 0x44 && pl[5] == 0xAC);  /* 44100 = 0xAC44, little-endian */
    ay_status_t b;
    CHECK(ay_status_decode(pl, sizeof(pl), &b) == 0);
    CHECK(memcmp(&a, &b, sizeof(a)) == 0);
    CHECK(ay_status_decode(pl, sizeof(pl) - 1, &b) == -1);

    reset_all();
    uint8_t f[AY_PROTO_MAX_FRAME];
    size_t n = make(f, AY_CMD_STATUS, pl, sizeof(pl));
    ay_parser_feed(&g_p, f, n);
    CHECK(g_c.n_frames == 1 && g_c.frames[0].cmd == 0x86 && g_c.frames[0].len == AY_STATUS_PAYLOAD_LEN);
}

int main(void)
{
    test_crc();
    test_encode();
    test_simple();
    test_junk_resync();
    test_bad_crc();
    test_len();
    test_header_check();
    test_split();
    test_truncated_then_good();
    test_random_noise();
    test_reset();
    test_status();
    if (g_fail) {
        printf("\n%d check(s) FAILED\n", g_fail);
        return 1;
    }
    printf("\nall tests passed\n");
    return 0;
}
