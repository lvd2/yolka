/*
 * ay_synth.c: see ay_synth.h.
 */
#include "ay_synth.h"

#include <string.h>

const uint8_t ay_synth_reg_mask[16] = {
    0xFF, 0x0F,     /* R0/R1   tone A fine / coarse   */
    0xFF, 0x0F,     /* R2/R3   tone B                 */
    0xFF, 0x0F,     /* R4/R5   tone C                 */
    0x1F,           /* R6      noise period           */
    0xFF,           /* R7      mixer / port direction */
    0x1F, 0x1F, 0x1F, /* R8..R10 volume (bit 4 = envelope) */
    0xFF, 0xFF,     /* R11/R12 envelope period        */
    0x0F,           /* R13     envelope shape         */
    0xFF, 0xFF,     /* R14/R15 I/O ports A / B        */
};

bool ay_synth_clock_ok(uint32_t sample_rate, uint32_t clock_hz)
{
    /* Same condition as ayumi_configure()'s return value, with a small margin. */
    return clock_hz >= 100000u && (double)clock_hz < 0.999 * 64.0 * (double)sample_rate;
}

static void apply_pans(ay_synth_t *s)
{
    float side = s->pan_side;
    float pa, pb, pc;
    switch (s->stereo) {
    case AY_SYNTH_STEREO_ACB:
        pa = side;
        pc = 0.5f;
        pb = 1.0f - side;
        break;
    case AY_SYNTH_STEREO_MONO:
        pa = pb = pc = 0.5f;
        break;
    case AY_SYNTH_STEREO_ABC:
    default:
        pa = side;
        pb = 0.5f;
        pc = 1.0f - side;
        break;
    }
    /* Linear pan (is_eqp = 0): side channels sum to 1, as with a resistor mixer. */
    ayumi_set_pan(&s->ay, 0, pa, 0);
    ayumi_set_pan(&s->ay, 1, pb, 0);
    ayumi_set_pan(&s->ay, 2, pc, 0);
}

static void update_mixer(ay_synth_t *s, int ch)
{
    uint8_t r7 = s->regs[7];
    ayumi_set_mixer(&s->ay, ch,
                    (r7 >> ch) & 1,                     /* tone off  */
                    (r7 >> (ch + 3)) & 1,               /* noise off */
                    (s->regs[8 + ch] >> 4) & 1);        /* envelope on */
}

/* Push the stored value of reg into ayumi. */
static void apply_reg(ay_synth_t *s, uint8_t reg)
{
    const uint8_t *r = s->regs;
    switch (reg) {
    case 0:
    case 1:
        ayumi_set_tone(&s->ay, 0, (r[1] << 8) | r[0]);
        break;
    case 2:
    case 3:
        ayumi_set_tone(&s->ay, 1, (r[3] << 8) | r[2]);
        break;
    case 4:
    case 5:
        ayumi_set_tone(&s->ay, 2, (r[5] << 8) | r[4]);
        break;
    case 6:
        ayumi_set_noise(&s->ay, r[6]);
        break;
    case 7:
        update_mixer(s, 0);
        update_mixer(s, 1);
        update_mixer(s, 2);
        break;
    case 8:
    case 9:
    case 10:
        ayumi_set_volume(&s->ay, reg - 8, r[reg] & 0x0F);
        update_mixer(s, reg - 8);
        break;
    case 11:
    case 12:
        ayumi_set_envelope(&s->ay, (r[12] << 8) | r[11]);
        break;
    case 13:
        ayumi_set_envelope_shape(&s->ay, r[13]);   /* restarts the envelope */
        break;
    default:
        break;      /* R14/R15: no sound effect */
    }
}

static void notify_io(ay_synth_t *s)
{
    if (s->io_cb) {
        s->io_cb(s->io_ctx, s->regs[7], s->regs[14], s->regs[15]);
    }
}

static void configure_and_replay(ay_synth_t *s)
{
    ayumi_configure(&s->ay, s->chip == AY_SYNTH_CHIP_YM, (double)s->clock_hz, (int)s->sample_rate);
    apply_pans(s);
    for (uint8_t reg = 0; reg <= 13; reg++) {
        apply_reg(s, reg);
    }
}

bool ay_synth_init(ay_synth_t *s, uint32_t sample_rate, uint32_t clock_hz,
                   uint8_t chip, uint8_t stereo, float pan_side, bool has_port_b)
{
    memset(s, 0, sizeof(*s));
    if (!ay_synth_clock_ok(sample_rate, clock_hz)) {
        return false;
    }
    s->sample_rate = sample_rate;
    s->clock_hz = clock_hz;
    s->chip = chip > AY_SYNTH_CHIP_YM ? AY_SYNTH_CHIP_AY : chip;
    s->stereo = stereo > AY_SYNTH_STEREO_MONO ? AY_SYNTH_STEREO_ABC : stereo;
    s->pan_side = pan_side < 0.0f ? 0.0f : (pan_side > 0.5f ? 0.5f : pan_side);
    s->has_port_b = has_port_b;
    ay_synth_reset(s);
    return true;
}

void ay_synth_set_io_cb(ay_synth_t *s, ay_synth_io_cb_t cb, void *ctx)
{
    s->io_cb = cb;
    s->io_ctx = ctx;
}

void ay_synth_reset(ay_synth_t *s)
{
    memset(s->regs, 0, sizeof(s->regs));
    s->regs[7] = 0xFF;
    configure_and_replay(s);
    notify_io(s);
}

void ay_synth_write(ay_synth_t *s, uint8_t reg, uint8_t val)
{
    if (reg > 15) {
        return;
    }
    if (reg == 15 && !s->has_port_b) {
        return;                         /* AY-3-8912 has no port B */
    }
    s->regs[reg] = val & ay_synth_reg_mask[reg];
    apply_reg(s, reg);
    if (reg == 7 || reg == 14 || reg == 15) {
        notify_io(s);
    }
}

bool ay_synth_reconfigure(ay_synth_t *s, uint32_t clock_hz, uint8_t chip, uint8_t stereo)
{
    if (!ay_synth_clock_ok(s->sample_rate, clock_hz) || chip > AY_SYNTH_CHIP_YM ||
        stereo > AY_SYNTH_STEREO_MONO) {
        return false;
    }
    s->clock_hz = clock_hz;
    s->chip = chip;
    s->stereo = stereo;
    configure_and_replay(s);
    return true;
}
