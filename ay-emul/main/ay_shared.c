#include "ay_shared.h"

#include <string.h>

ay_shared_t g_ay;

void ay_shared_init(uint32_t clock_hz, uint8_t chip, uint8_t stereo, uint8_t volume)
{
    /* Called before any task starts: plain initialisation is fine. */
    atomic_init(&g_ay.ring.head, 0u);
    atomic_init(&g_ay.ring.tail, 0u);
    atomic_init(&g_ay.reset_word, 0u);
    atomic_init(&g_ay.cfg_seq, 0u);
    atomic_init(&g_ay.cfg_clock, clock_hz);
    atomic_init(&g_ay.cfg_packed, ay_pack_cfg(chip, stereo, volume));
    atomic_init(&g_ay.active_clock, clock_hz);
    atomic_init(&g_ay.active_packed, ay_pack_cfg(chip, stereo, volume));
    atomic_init(&g_ay.err_crc, 0u);
    atomic_init(&g_ay.err_len, 0u);
    atomic_init(&g_ay.err_cmd, 0u);
    atomic_init(&g_ay.err_uart, 0u);
    atomic_init(&g_ay.err_ring_full, 0u);
    atomic_init(&g_ay.frames_ok, 0u);
    atomic_init(&g_ay.err_late, 0u);
    atomic_init(&g_ay.err_dac, 0u);
    atomic_init(&g_ay.measured_rate_centihz, 0u);
    atomic_init(&g_ay.render_load_permille, 0u);
    atomic_init(&g_ay.shutdown_req, 0u);
    atomic_init(&g_ay.shutdown_done, 0u);
    memset(g_ay.ring.ev, 0, sizeof(g_ay.ring.ev));
}
