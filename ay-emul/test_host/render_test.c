/*
 * PC tests for the portable audio path: ayumi (float build) + ay_synth + quantize.h.
 *
 *   ./render_test check            automatic checks (exit code != 0 on failure)
 *   ./render_test dump  file.f32   raw float stereo of a fixed test song (for float/double compare)
 *   ./render_test snr   a.f32 b.f32
 *   ./render_test wav   file.wav   8-bit stereo WAV of the test song, exactly as the DAC gets it
 *
 * Build with `make` (builds a float and a double variant, see Makefile).
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ay_synth.h"
#include "quantize.h"

#define SR      44100u
#define CLOCK   1773400u
#define SCALE   (127.0f / 1.5f)

static int g_fail;
#define CHECK(c) do { if (!(c)) { printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); g_fail++; } } while (0)

static ay_synth_t S;    /* large: keep static */

static void init_synth(uint8_t chip, uint8_t stereo, bool port_b)
{
    if (!ay_synth_init(&S, SR, CLOCK, chip, stereo, 0.10f, port_b)) {
        printf("init failed\n");
        exit(2);
    }
}

/* Test song: 8 seconds touching tone, noise, envelope, volume fades, R13 restarts. */
static void song_step(unsigned frame)
{
    static const uint16_t notes[] = {252, 224, 200, 189, 168, 150, 133, 126};
    unsigned n = frame % 8;
    ay_synth_write(&S, 7, 0x38 | (frame & 16 ? 0x00 : 0x04) | (frame >= 300 ? 0x00 : 0x20)); /* tones on, noise on C sometimes */
    ay_synth_write(&S, 0, notes[n] & 0xFF);
    ay_synth_write(&S, 1, notes[n] >> 8);
    ay_synth_write(&S, 2, (notes[(n + 2) % 8] * 2) & 0xFF);
    ay_synth_write(&S, 3, (notes[(n + 2) % 8] * 2) >> 8);
    ay_synth_write(&S, 4, 0x80);
    ay_synth_write(&S, 5, 0x01);
    ay_synth_write(&S, 6, (uint8_t)(frame & 0x1F));
    ay_synth_write(&S, 8, (uint8_t)(15 - (frame % 16)));            /* A: volume fade */
    ay_synth_write(&S, 9, 0x10);                                    /* B: envelope */
    ay_synth_write(&S, 10, frame < 200 ? 8 : (uint8_t)((400 - frame % 400) / 30));
    ay_synth_write(&S, 11, 0x00);
    ay_synth_write(&S, 12, 0x08);
    if (frame % 16 == 0) {
        ay_synth_write(&S, 13, 0x0E);                               /* restart every 16 frames */
    }
}

static void render_song(void (*sink)(float l, float r, void *ctx), void *ctx)
{
    init_synth(AY_SYNTH_CHIP_AY, AY_SYNTH_STEREO_ABC, true);
    const unsigned frames = 400;                                    /* 8 s at 50 Hz */
    const unsigned spf = SR / 50;
    for (unsigned f = 0; f < frames; f++) {
        song_step(f);
        for (unsigned i = 0; i < spf; i++) {
            float l, r;
            ay_synth_render(&S, &l, &r);
            sink(l, r, ctx);
        }
    }
}

/* ------------------------------------------------------------ dump / snr / wav */

static void sink_f32(float l, float r, void *ctx)
{
    float v[2] = {l, r};
    fwrite(v, sizeof(v), 1, (FILE *)ctx);
}

typedef struct {
    FILE *f;
    ay_quant_t ql, qr;
    unsigned n;
} wav_ctx_t;

static void sink_wav(float l, float r, void *ctx)
{
    wav_ctx_t *w = ctx;
    uint8_t b[2] = {ay_quant_shape(&w->ql, 128.0f + l * SCALE), ay_quant_shape(&w->qr, 128.0f + r * SCALE)};
    fwrite(b, 2, 1, w->f);
    w->n++;
}

static void put32(FILE *f, uint32_t v) { fputc(v & 255, f); fputc((v >> 8) & 255, f); fputc((v >> 16) & 255, f); fputc(v >> 24, f); }
static void put16(FILE *f, uint16_t v) { fputc(v & 255, f); fputc(v >> 8, f); }

static int write_wav(const char *path)
{
    wav_ctx_t w = {0};
    w.f = fopen(path, "wb");
    if (!w.f) {
        perror(path);
        return 1;
    }
    ay_quant_init(&w.ql, 1);
    ay_quant_init(&w.qr, 2);
    fwrite("RIFF\0\0\0\0WAVEfmt ", 16, 1, w.f);
    put32(w.f, 16); put16(w.f, 1); put16(w.f, 2); put32(w.f, SR); put32(w.f, SR * 2); put16(w.f, 2); put16(w.f, 8);
    fwrite("data\0\0\0\0", 8, 1, w.f);
    render_song(sink_wav, &w);
    fseek(w.f, 4, SEEK_SET);
    put32(w.f, 36 + w.n * 2);
    fseek(w.f, 40, SEEK_SET);
    put32(w.f, w.n * 2);
    fclose(w.f);
    printf("wrote %s (%u frames, 8-bit stereo, as sent to the DAC)\n", path, w.n);
    return 0;
}

/*
 * Float vs double ayumi.
 * Sample-exact SNR only means something over a short stretch: float and
 * double place an internal chip tick very slightly differently (x += step
 * rounding). As soon as one register write lands one tick earlier relative
 * to the chip clock, the noise LFSR and tone phases run shifted. Both results
 * are equally valid (a real AY's write timing against its clock is
 * arbitrary). So: SNR over the first 40 ms, before the first such event,
 * plus per-100 ms RMS level over the whole song.
 */
static int snr(const char *a, const char *b)
{
    FILE *fa = fopen(a, "rb"), *fb = fopen(b, "rb");
    if (!fa || !fb) {
        printf("cannot open inputs\n");
        return 2;
    }
    const unsigned long short_n = 2 * SR / 25;                  /* 40 ms, stereo */
    const unsigned long blk = 2 * SR / 10;                      /* 100 ms, stereo */
    double sig = 0, err = 0, ea = 0, eb = 0, worst_db = 0;
    float va, vb;
    unsigned long n = 0;
    while (fread(&va, 4, 1, fa) == 1 && fread(&vb, 4, 1, fb) == 1) {
        if (n < short_n) {
            sig += (double)vb * vb;
            err += ((double)va - vb) * ((double)va - vb);
        }
        ea += (double)va * va;
        eb += (double)vb * vb;
        n++;
        if (n % blk == 0) {
            if (eb > 1e-3 * blk) {
                double d = fabs(10.0 * log10(ea / eb));
                worst_db = d > worst_db ? d : worst_db;
            }
            ea = eb = 0;
        }
    }
    fclose(fa);
    fclose(fb);
    double db = 10.0 * log10(sig / (err > 0 ? err : 1e-30));
    printf("float vs double ayumi: SNR over first 40 ms %.1f dB (need > 70), "
           "worst 100 ms RMS level difference %.3f dB (need < 0.2)\n", db, worst_db);
    return (db > 70.0 && worst_db < 0.2) ? 0 : 1;
}

/* ------------------------------------------------------------ checks */

static void check_silence(void)
{
    printf("silence after reset gives exactly code 128 (noise shaping on)\n");
    init_synth(AY_SYNTH_CHIP_AY, AY_SYNTH_STEREO_ABC, true);
    ay_quant_t q;
    ay_quant_init(&q, 1);
    int bad = 0;
    for (int i = 0; i < 20000; i++) {
        float l, r;
        ay_synth_render(&S, &l, &r);
        if (ay_quant_shape(&q, 128.0f + l * SCALE) != 128 || r != 0.0f) {
            bad++;
        }
    }
    CHECK(bad == 0);
}

static double measure_freq(int seconds)
{
    /* frequency of the left output by rising zero crossings with linear interpolation */
    float prev = 0;
    double first = -1, last = -1;
    long crossings = 0;
    for (long i = 0; i < (long)SR * seconds; i++) {
        float l, r;
        ay_synth_render(&S, &l, &r);
        if (i > (long)SR / 10 && prev < 0 && l >= 0) {     /* skip DC filter settling */
            double t = (double)(i - 1) + prev / (prev - l);
            if (first < 0) {
                first = t;
            } else {
                crossings++;
            }
            last = t;
        }
        prev = l;
    }
    return crossings > 0 ? (double)SR * crossings / (last - first) : 0;
}

static void check_tone(void)
{
    printf("tone A, period 252: expect %.3f Hz\n", CLOCK / (16.0 * 252));
    init_synth(AY_SYNTH_CHIP_AY, AY_SYNTH_STEREO_ABC, true);
    ay_synth_write(&S, 0, 252);
    ay_synth_write(&S, 1, 0);
    ay_synth_write(&S, 7, 0x3E);
    ay_synth_write(&S, 8, 15);
    double f = measure_freq(3);
    double want = CLOCK / (16.0 * 252);
    printf("  measured %.3f Hz (%.1f ppm)\n", f, (f - want) / want * 1e6);
    CHECK(fabs(f - want) / want < 1e-4);

    printf("tone A, period 4000 (12-bit): expect %.4f Hz\n", CLOCK / (16.0 * 4000));
    ay_synth_write(&S, 0, 4000 & 0xFF);
    ay_synth_write(&S, 1, 4000 >> 8);
    f = measure_freq(4);
    want = CLOCK / (16.0 * 4000);
    printf("  measured %.4f Hz\n", f);
    CHECK(fabs(f - want) / want < 1e-3);
}

static void check_masks_and_ports(void)
{
    printf("register masks, R15 ignored on AY-3-8912\n");
    init_synth(AY_SYNTH_CHIP_AY, AY_SYNTH_STEREO_ABC, false);
    for (int r = 0; r < 16; r++) {
        ay_synth_write(&S, (uint8_t)r, 0xFF);
    }
    static const uint8_t want[16] = {0xFF, 0x0F, 0xFF, 0x0F, 0xFF, 0x0F, 0x1F, 0xFF,
                                     0x1F, 0x1F, 0x1F, 0xFF, 0xFF, 0x0F, 0xFF, 0x00};
    CHECK(memcmp(S.regs, want, 16) == 0);
    CHECK(S.ay.channels[0].tone_period == 0xFFF);
    CHECK(S.ay.noise_period == 0x1F);
    CHECK(S.ay.channels[0].e_on == 1);
    ay_synth_write(&S, 16, 1);                   /* out of range: ignored */

    init_synth(AY_SYNTH_CHIP_AY, AY_SYNTH_STEREO_ABC, true);
    ay_synth_write(&S, 15, 0xA5);
    CHECK(S.regs[15] == 0xA5);

    printf("reset: all registers 0, R7 = 0xFF\n");
    ay_synth_reset(&S);
    static const uint8_t rst[16] = {0, 0, 0, 0, 0, 0, 0, 0xFF, 0, 0, 0, 0, 0, 0, 0, 0};
    CHECK(memcmp(S.regs, rst, 16) == 0);
    CHECK(S.ay.channels[0].t_off == 1 && S.ay.channels[0].n_off == 1);
}

static void check_r13_restart(void)
{
    printf("R13 with the same value restarts the envelope\n");
    init_synth(AY_SYNTH_CHIP_AY, AY_SYNTH_STEREO_ABC, true);
    ay_synth_write(&S, 11, 0x10);
    ay_synth_write(&S, 12, 0x00);
    ay_synth_write(&S, 13, 0x0D);                /* attack then hold: rises 0 -> 31 */
    float l, r;
    for (int i = 0; i < 2000; i++) {
        ay_synth_render(&S, &l, &r);
    }
    int before = S.ay.envelope;
    ay_synth_write(&S, 13, 0x0D);                /* same value */
    int after = S.ay.envelope;
    printf("  envelope step before %d, after rewrite %d\n", before, after);
    CHECK(before > 0 && after == 0);
}

static void check_reconfigure(void)
{
    printf("reconfigure keeps registers; bad clock rejected\n");
    init_synth(AY_SYNTH_CHIP_AY, AY_SYNTH_STEREO_ABC, true);
    ay_synth_write(&S, 0, 100);
    ay_synth_write(&S, 8, 12);
    CHECK(ay_synth_reconfigure(&S, 2000000, AY_SYNTH_CHIP_YM, AY_SYNTH_STEREO_ACB));
    CHECK(S.regs[0] == 100 && S.regs[8] == 12 && S.ay.channels[0].tone_period == 100);
    CHECK(S.ay.channels[0].volume == 12);
    CHECK(!ay_synth_reconfigure(&S, 3000000, AY_SYNTH_CHIP_AY, AY_SYNTH_STEREO_ABC));   /* >= 64*SR */
    CHECK(S.clock_hz == 2000000);
    CHECK(ay_synth_clock_ok(SR, 2800000));
    CHECK(!ay_synth_clock_ok(32000, 2100000));
}

static void check_peak(void)
{
    printf("worst-case peak: all channels switch to constant full level at once\n");
    init_synth(AY_SYNTH_CHIP_AY, AY_SYNTH_STEREO_ABC, true);
    float l, r, peak = 0, peak_tone = 0;
    for (int i = 0; i < 5000; i++) {
        ay_synth_render(&S, &l, &r);
    }
    ay_synth_write(&S, 7, 0x3F);                 /* tone+noise off: output = volume level */
    ay_synth_write(&S, 8, 15);
    ay_synth_write(&S, 9, 15);
    ay_synth_write(&S, 10, 15);
    for (int i = 0; i < 5000; i++) {
        ay_synth_render(&S, &l, &r);
        peak = fmaxf(peak, fmaxf(fabsf(l), fabsf(r)));
    }
    /* in-phase full-volume squares */
    ay_synth_reset(&S);
    for (int c = 0; c < 3; c++) {
        ay_synth_write(&S, (uint8_t)(2 * c), 200);
        ay_synth_write(&S, (uint8_t)(8 + c), 15);
    }
    ay_synth_write(&S, 7, 0x38);
    for (int i = 0; i < 44100; i++) {
        ay_synth_render(&S, &l, &r);
        if (i > 5000) {
            peak_tone = fmaxf(peak_tone, fmaxf(fabsf(l), fabsf(r)));
        }
    }
    printf("  step peak %.3f, in-phase square peak %.3f (scale assumes 1.5)\n", peak, peak_tone);
    CHECK(peak < 1.75f);
}

static void check_saturation(void)
{
    printf("saturation: no wraparound\n");
    ay_quant_t q;
    ay_quant_init(&q, 1);
    CHECK(ay_quant_shape(&q, 400.0f) == 255);
    CHECK(ay_quant_shape(&q, -300.0f) == 0);
    CHECK(ay_quant_round(255.6f) == 255);
    CHECK(ay_quant_round(-0.7f) == 0);
    CHECK(ay_quant_round(-5.0f) == 0);
    for (int i = 0; i < 1000; i++) {
        uint8_t v = ay_quant_tpdf(&q, 254.9f);
        CHECK(v >= 253);
        if (v < 253) {
            break;
        }
    }
    /* after saturation the error feedback must not run away */
    ay_quant_init(&q, 1);
    for (int i = 0; i < 100; i++) {
        ay_quant_shape(&q, 300.0f);
    }
    CHECK(ay_quant_shape(&q, 128.0f) >= 127);
}

static void check_noise_shaping(void)
{
    printf("noise shaping: less quantisation noise below ~4 kHz on a slow, quiet fade\n");
    /* quiet 300 Hz sine fading out over 1 s, peak 3 LSB */
    double lp_round = 0, lp_shape = 0;
    ay_quant_t q;
    ay_quant_init(&q, 1);
    double acc_r = 0, acc_s = 0;     /* one-pole low-pass of the error, fc ~ 3.5 kHz */
    const double a = 1.0 - exp(-2.0 * M_PI * 3500.0 / SR);
    for (unsigned i = 0; i < SR; i++) {
        float v = 128.0f + 3.0f * (1.0f - (float)i / SR) * sinf(2.0f * (float)M_PI * 300.0f * (float)i / SR);
        double er = (double)ay_quant_round(v) - v;
        double es = (double)ay_quant_shape(&q, v) - v;
        acc_r += a * (er - acc_r);
        acc_s += a * (es - acc_s);
        lp_round += acc_r * acc_r;
        lp_shape += acc_s * acc_s;
    }
    double gain_db = 10.0 * log10(lp_round / lp_shape);
    printf("  low-band error power: round %.4f, shaped %.4f (%.1f dB better)\n", lp_round / SR, lp_shape / SR, gain_db);
    CHECK(gain_db > 3.0);
}

static void check_stereo(void)
{
    printf("stereo: ABC puts A left, C right; mono is equal on both sides\n");
    float l, r;
    double el = 0, er = 0;
    init_synth(AY_SYNTH_CHIP_AY, AY_SYNTH_STEREO_ABC, true);
    ay_synth_write(&S, 0, 100);
    ay_synth_write(&S, 7, 0x3E);
    ay_synth_write(&S, 8, 15);
    for (int i = 0; i < 20000; i++) {
        ay_synth_render(&S, &l, &r);
        el += l * l;
        er += r * r;
    }
    CHECK(el > 50 * er);                         /* pan 0.1: (0.9/0.1)^2 = 81 */
    init_synth(AY_SYNTH_CHIP_AY, AY_SYNTH_STEREO_MONO, true);
    ay_synth_write(&S, 0, 100);
    ay_synth_write(&S, 7, 0x3E);
    ay_synth_write(&S, 8, 15);
    int diff = 0;
    for (int i = 0; i < 20000; i++) {
        ay_synth_render(&S, &l, &r);
        diff += (l != r);
    }
    CHECK(diff == 0);
}

int main(int argc, char **argv)
{
    if (argc >= 3 && strcmp(argv[1], "dump") == 0) {
        FILE *f = fopen(argv[2], "wb");
        if (!f) {
            perror(argv[2]);
            return 2;
        }
        render_song(sink_f32, f);
        fclose(f);
        return 0;
    }
    if (argc >= 4 && strcmp(argv[1], "snr") == 0) {
        return snr(argv[2], argv[3]);
    }
    if (argc >= 3 && strcmp(argv[1], "wav") == 0) {
        return write_wav(argv[2]);
    }
    if (argc >= 2 && strcmp(argv[1], "check") == 0) {
        printf("ayumi sample type: %s\n", sizeof(ayumi_real) == 4 ? "float" : "double");
        check_silence();
        check_tone();
        check_masks_and_ports();
        check_r13_restart();
        check_reconfigure();
        check_peak();
        check_saturation();
        check_noise_shaping();
        check_stereo();
        printf(g_fail ? "\n%d check(s) FAILED\n" : "\nall checks passed\n", g_fail);
        return g_fail ? 1 : 0;
    }
    printf("usage: %s check | dump out.f32 | snr a.f32 b.f32 | wav out.wav\n", argv[0]);
    return 2;
}
