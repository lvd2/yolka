/*
 * device_sim: the firmware's protocol + audio path on a PC.
 * Reads a byte stream (what the host would send over the UART) from stdin,
 * runs it through ay_proto -> ay_cmd -> ring -> ay_engine, and writes the
 * 8-bit stereo output (exactly what the DAC would get) to a WAV file.
 * After each FRAME, or each WRITE_REGS_AT with a non-zero delay, it renders
 * samples_per_frame samples (default 882 = 44100 / 50), as if the host paced
 * frames in real time.
 *
 *   device_sim out.wav [samples_per_frame] < stream.bin
 * Prints the status counters as key=value lines at the end.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ay_cmd.h"
#include "ay_engine.h"
#include "ay_proto.h"
#include "ay_shared.h"

#define SR 44100u
#define BLOCK 128

static FILE *g_wav;
static unsigned long g_frames_out;
static unsigned g_spf = 882;
static unsigned long g_debt;     /* samples still to render */

static void put32(FILE *f, uint32_t v) { fputc(v & 255, f); fputc((v >> 8) & 255, f); fputc((v >> 16) & 255, f); fputc(v >> 24, f); }
static void put16(FILE *f, uint16_t v) { fputc(v & 255, f); fputc(v >> 8, f); }

static void render_debt(void)
{
    uint8_t out[BLOCK * 2];
    while (g_debt >= BLOCK) {
        ay_engine_render(out, BLOCK);
        fwrite(out, 1, sizeof(out), g_wav);
        g_frames_out += BLOCK;
        g_debt -= BLOCK;
    }
}

static void on_frame(void *ctx, uint8_t cmd, const uint8_t *pl, uint8_t len)
{
    ay_cmd_on_frame(ctx, cmd, pl, len);
    if (cmd == AY_CMD_FRAME || (cmd == AY_CMD_WRITE_REGS_AT && ay_get_u16(pl) != 0)) {
        g_debt += g_spf;
        render_debt();
    }
}

static void reply(void *ctx, const uint8_t *frame, size_t len)
{
    (void)ctx;
    (void)frame;
    (void)len;      /* PING replies are dropped here */
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: %s out.wav [samples_per_frame] < stream.bin\n", argv[0]);
        return 2;
    }
    if (argc > 2) {
        g_spf = (unsigned)atoi(argv[2]);
    }
    g_wav = fopen(argv[1], "wb");
    if (!g_wav) {
        perror(argv[1]);
        return 2;
    }
    fwrite("RIFF\0\0\0\0WAVEfmt ", 16, 1, g_wav);
    put32(g_wav, 16); put16(g_wav, 1); put16(g_wav, 2); put32(g_wav, SR); put32(g_wav, SR * 2); put16(g_wav, 2); put16(g_wav, 8);
    fwrite("data\0\0\0\0", 8, 1, g_wav);

    ay_shared_init(1773400, 0, 0, 255);
    ay_engine_cfg_t cfg = {
        .sample_rate = SR, .clock_hz = 1773400, .chip = 0, .stereo = 0, .volume = 255,
        .has_port_b = true, .pan_side = 0.1f, .out_scale = 127.0f / 1.5f,
        .fade_ms = 5, .volume_ramp_ms = 10, .lead_samples = 2048, .resync_samples = 4410,
    };
    ay_engine_init(&cfg, NULL, NULL);
    ay_cmd_init(SR, reply, NULL);
    static ay_parser_t p;
    ay_parser_init(&p, on_frame, ay_cmd_on_error, NULL);
    ay_parser_set_header_check(&p, ay_cmd_header_ok);

    uint8_t buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), stdin)) > 0) {
        ay_parser_feed(&p, buf, n);
    }
    ay_parser_flush(&p);
    g_debt += SR / 2;               /* half a second of tail (lead + fade-out) */
    render_debt();

    fseek(g_wav, 4, SEEK_SET);
    put32(g_wav, 36 + g_frames_out * 2);
    fseek(g_wav, 40, SEEK_SET);
    put32(g_wav, g_frames_out * 2);
    fclose(g_wav);

    ay_status_t st;
    ay_cmd_build_status(&st);
    printf("frames_ok=%u err_crc=%u err_len=%u err_cmd=%u err_ring_full=%u err_late=%u out_seconds=%.1f clock=%u chip=%u\n",
           st.frames_ok, st.err_crc, st.err_len, st.err_cmd, st.err_ring_full, st.err_late,
           g_frames_out / (double)SR, st.clock_hz, st.chip);
    return 0;
}
