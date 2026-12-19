/*
 * audio_task.c: drives the ESP32 built-in DAC in continuous (DMA) mode.
 *
 * Runs on core 1. The audio path (the main loop below plus ay_engine) uses no
 * malloc/free, no printf/ESP_LOG and no mutex of its own. Its only link to the
 * UART task is the lock-free state in ay_shared.h. (dac_continuous_write()
 * takes the driver's own internal mutex; nobody else uses the handle, so
 * that never blocks.)
 *
 * DMA buffer sizing: ESP32 DAC DMA slots are 16 bits wide (only the high 8
 * bits reach the DAC). With CONFIG_DAC_DMA_AUTO_16BIT_ALIGN (the IDF default)
 * the driver widens our 8-bit samples; without it we widen them here. In IDF
 * v5.x dac_continuous_write() splits any write that is smaller than two DMA
 * buffers into two halves (to keep the DMA from running dry on a short
 * buffer). So with buf_size = one block of 16-bit slots, every block becomes
 * exactly two descriptors of half a block each. Every split is on a whole
 * stereo frame, because BLOCK_FRAMES is a multiple of 8. The DMA queue
 * therefore holds DESC_NUM * BLOCK_FRAMES / 2 frames.
 *
 * Latency (event received -> sound at the pin), defaults 44.1 kHz, block 128,
 * 4 descriptors: wait for the next block start (0..128 frames) + DMA queue
 * (4 * 64 = 256 frames) = 5.8 .. 8.7 ms, plus about 0.1 ms of UART time at
 * 921600 baud.
 */
#include "audio_task.h"

#include <math.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/dac_continuous.h"
#include "esp_attr.h"
#include "esp_clk_tree.h"
#include "esp_cpu.h"
#include "esp_log.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "sdkconfig.h"

#include "ay_engine.h"
#include "ay_shared.h"
#include "io_ports.h"
#include "quantize.h"

static const char *TAG = "audio";

#define SR              ((uint32_t)CONFIG_AY_SAMPLE_RATE)
#define FRAMES          CONFIG_AY_BLOCK_FRAMES
_Static_assert(FRAMES % 8 == 0, "CONFIG_AY_BLOCK_FRAMES must be a multiple of 8");

#if CONFIG_AY_DAC_MONO
#define OUT_CH          1
#else
#define OUT_CH          2
#endif

#define BLOCK_SAMPLES   (FRAMES * OUT_CH)
#define DMA_BUF_BYTES   (BLOCK_SAMPLES * 2)         /* one block of 16-bit DMA slots */
_Static_assert(DMA_BUF_BYTES >= 32 && DMA_BUF_BYTES <= 4092, "DMA buffer must be 32..4092 bytes");

#if CONFIG_AY_DAC_CLK_APLL
#define DAC_CLK_SRC     DAC_DIGI_CLK_SRC_APLL
#define DAC_CLK_NAME    "APLL"
#else
#define DAC_CLK_SRC     DAC_DIGI_CLK_SRC_DEFAULT
#define DAC_CLK_NAME    "PLL_D2"
#endif

#if CONFIG_AY_DAC_MONO || CONFIG_AY_DAC_FREQ_IS_PER_CHANNEL
#define DAC_FREQ_HZ     SR
#else
#define DAC_FREQ_HZ     (SR * 2u)
#endif

/* The loudest one-side sum with linear pans is 1.5 (measured in test_host: 1.505). */
#define OUT_SCALE       (127.0f / 1.5f * (float)CONFIG_AY_OUTPUT_GAIN_PERCENT / 100.0f)

#define WDT_FEED_BLOCKS 16u
#define DAC_TIMEOUT_MS  200

static uint8_t s_codes[BLOCK_SAMPLES];              /* engine output, 8-bit codes */
#if !CONFIG_DAC_DMA_AUTO_16BIT_ALIGN
static uint16_t s_wide[BLOCK_SAMPLES];              /* code in the high byte */
#endif
static dac_continuous_handle_t s_dac;

uint32_t audio_sample_rate(void)
{
    return SR;
}

/* ------------------------------------------------------------ DAC */

/* DMA ran out of data (underrun), or the last buffer during shutdown. */
static bool IRAM_ATTR on_dac_stop(dac_continuous_handle_t handle, const dac_event_data_t *event, void *user_data)
{
    (void)handle;
    (void)event;
    (void)user_data;
    if (!atomic_load_explicit(&g_ay.shutdown_req, memory_order_relaxed)) {
        ay_count(&g_ay.err_dac);
    }
    return false;
}

static void dac_init(void)
{
    dac_continuous_config_t cfg = {
        .chan_mask = DAC_CHANNEL_MASK_ALL,          /* CH0 = GPIO25, CH1 = GPIO26 */
        .desc_num = CONFIG_AY_DMA_DESC_NUM,
        .buf_size = DMA_BUF_BYTES,
        .freq_hz = DAC_FREQ_HZ,
        .offset = 0,
        .clk_src = DAC_CLK_SRC,
#if CONFIG_AY_DAC_MONO
        .chan_mode = DAC_CHANNEL_MODE_SIMUL,
#else
        .chan_mode = DAC_CHANNEL_MODE_ALTER,        /* even samples -> CH0 (left), odd -> CH1 (right) */
#endif
    };
    ESP_ERROR_CHECK(dac_continuous_new_channels(&cfg, &s_dac));
    dac_event_callbacks_t cbs = {
        .on_convert_done = NULL,
        .on_stop = on_dac_stop,
    };
    ESP_ERROR_CHECK(dac_continuous_register_event_callback(s_dac, &cbs, NULL));
    ESP_ERROR_CHECK(dac_continuous_enable(s_dac));
    ESP_LOGI(TAG, "DAC %s, freq_hz=%u (%u Hz per channel), clock %s, %d desc x %d bytes, block %d frames",
             OUT_CH == 2 ? "stereo ALTER" : "mono SIMUL", (unsigned)DAC_FREQ_HZ, (unsigned)SR,
             DAC_CLK_NAME, CONFIG_AY_DMA_DESC_NUM, DMA_BUF_BYTES, FRAMES);
    ESP_LOGI(TAG, "latency %.1f .. %.1f ms (DMA queue %d frames + up to 1 block)",
             1000.0 * (CONFIG_AY_DMA_DESC_NUM * FRAMES / 2) / SR,
             1000.0 * (CONFIG_AY_DMA_DESC_NUM * FRAMES / 2 + FRAMES) / SR,
             CONFIG_AY_DMA_DESC_NUM * FRAMES / 2);
}

static void dac_out(void)
{
    uint8_t *buf = s_codes;
    size_t len = sizeof(s_codes);
#if !CONFIG_DAC_DMA_AUTO_16BIT_ALIGN
    for (int i = 0; i < BLOCK_SAMPLES; i++) {
        s_wide[i] = (uint16_t)s_codes[i] << 8;
    }
    buf = (uint8_t *)s_wide;
    len = sizeof(s_wide);
#endif
    size_t loaded = 0;
    esp_err_t err = dac_continuous_write(s_dac, buf, len, &loaded, DAC_TIMEOUT_MS);
    if (err != ESP_OK || loaded != len) {
        ay_count(&g_ay.err_dac);
    }
}

/* Raised-cosine DC ramp of all outputs from one code to another. Not used
 * while audio plays (startup/shutdown only). */
static void dc_ramp(float from, float to, uint32_t ms)
{
    uint32_t total = SR * ms / 1000u;
    if (total == 0) {
        total = 1;
    }
    for (uint32_t k = 0; k < total;) {
        for (int i = 0; i < FRAMES; i++) {
            float t = k < total ? (float)k / (float)total : 1.0f;
            uint8_t v = ay_quant_round(from + (to - from) * 0.5f * (1.0f - cosf((float)M_PI * t)));
            for (int c = 0; c < OUT_CH; c++) {
                s_codes[i * OUT_CH + c] = v;
            }
            if (k < total) {
                k++;
            }
        }
        dac_out();
    }
    memset(s_codes, ay_quant_round(to), sizeof(s_codes));      /* rest exactly at the end level */
    dac_out();
}

static void io_cb(void *ctx, uint8_t r7, uint8_t r14, uint8_t r15)
{
    (void)ctx;
    io_ports_apply(r7, r14, r15);
}

/* ------------------------------------------------------------ task */

void audio_task(void *arg)
{
    (void)arg;

    ay_engine_cfg_t cfg = {
        .sample_rate = SR,
        .clock_hz = CONFIG_AY_DEFAULT_CLOCK_HZ,
#if CONFIG_AY_DEFAULT_CHIP_YM
        .chip = AY_SYNTH_CHIP_YM,
#else
        .chip = AY_SYNTH_CHIP_AY,
#endif
#if CONFIG_AY_DEFAULT_STEREO_ACB
        .stereo = AY_SYNTH_STEREO_ACB,
#elif CONFIG_AY_DEFAULT_STEREO_MONO
        .stereo = AY_SYNTH_STEREO_MONO,
#else
        .stereo = AY_SYNTH_STEREO_ABC,
#endif
        .volume = CONFIG_AY_DEFAULT_VOLUME,
#if CONFIG_AY_PACKAGE_8912
        .has_port_b = false,
#else
        .has_port_b = true,
#endif
        .mono_out = OUT_CH == 1,
#if CONFIG_AY_DAC_SWAP_LR
        .swap_lr = true,
#else
        .swap_lr = false,
#endif
        .pan_side = (float)CONFIG_AY_PAN_SIDE_PERCENT / 100.0f,
        .out_scale = OUT_SCALE,
        .fade_ms = CONFIG_AY_FADE_MS,
        .volume_ramp_ms = CONFIG_AY_VOLUME_RAMP_MS,
        .lead_samples = CONFIG_AY_TIMELINE_LEAD_SAMPLES,
        .resync_samples = CONFIG_AY_TIMELINE_RESYNC_SAMPLES,
    };
    if (!ay_engine_init(&cfg, io_cb, NULL)) {
        ESP_LOGE(TAG, "default clock %d Hz is out of range for %u Hz output (needs < 64 * rate)",
                 CONFIG_AY_DEFAULT_CLOCK_HZ, (unsigned)SR);
        abort();
    }

    dac_init();
    bool wdt = (esp_task_wdt_add(NULL) == ESP_OK);
    ESP_LOGI(TAG, "running on core %d, task watchdog %s", xPortGetCoreID(), wdt ? "fed every 16 blocks" : "off");
    /* No logging from here on: once the DMA runs, a blocking console write
     * (~9 ms per line at 115200) would outlast the 5.8 ms DMA queue. */

    /* Power-up: the DAC sits at 0 V; ramp slowly to mid-scale (~1.65 V).
     * The engine then fades the audio in from silence. */
    dc_ramp(0.0f, 128.0f, CONFIG_AY_STARTUP_RAMP_MS);

    /* Sample-rate measurement. Once the DMA queue is full, write() returns at
     * the pace the DAC consumes data, so frames / time = the real output rate. */
    const uint32_t meas_every = (SR + FRAMES - 1) / FRAMES;    /* about once a second */
    uint32_t blocks = 0;
    int64_t t_start = esp_timer_get_time();
    int64_t t0 = 0;
    uint64_t pos0 = 0;
    bool meas = false;
    unsigned dac_err_seen = atomic_load_explicit(&g_ay.err_dac, memory_order_relaxed);

    /* Render load: CPU cycles spent in ay_engine_render vs real time. */
    uint32_t cpu_hz = 0;
    esp_clk_tree_src_get_freq_hz(SOC_MOD_CLK_CPU, ESP_CLK_TREE_SRC_FREQ_PRECISION_CACHED, &cpu_hz);
    uint64_t render_cycles = 0;

    for (;;) {
        if (atomic_load_explicit(&g_ay.shutdown_req, memory_order_acquire)) {
            ay_engine_request_mute();
        }

        uint32_t c0 = esp_cpu_get_cycle_count();
        ay_engine_render(s_codes, FRAMES);
        render_cycles += (uint32_t)(esp_cpu_get_cycle_count() - c0);
        dac_out();

        if (ay_engine_muted()) {
            break;
        }
        if ((++blocks % WDT_FEED_BLOCKS) == 0 && wdt) {
            esp_task_wdt_reset();
        }
        if (blocks % meas_every == 0) {
            int64_t t = esp_timer_get_time();
            if (cpu_hz) {
                /* cycles available in meas_every blocks = cpu_hz * meas_every * FRAMES / SR */
                uint64_t avail = (uint64_t)cpu_hz * meas_every * FRAMES / SR;
                atomic_store_explicit(&g_ay.render_load_permille, (unsigned)(render_cycles * 1000u / avail),
                                      memory_order_relaxed);
            }
            render_cycles = 0;
            uint64_t pos = ay_engine_position();
            unsigned dac_err = atomic_load_explicit(&g_ay.err_dac, memory_order_relaxed);
            if (dac_err != dac_err_seen) {          /* an underrun breaks the measurement: restart */
                dac_err_seen = dac_err;
                meas = false;
                t_start = t;
            }
            if (!meas) {
                if (t - t_start >= 1000000) {       /* let the queue fill first */
                    t0 = t;
                    pos0 = pos;
                    meas = true;
                }
            } else if (t - t0 >= 2000000) {
                uint64_t centihz = (pos - pos0) * 100000000ull / (uint64_t)(t - t0);
                atomic_store_explicit(&g_ay.measured_rate_centihz, (unsigned)centihz, memory_order_relaxed);
                if (t - t0 >= 60000000) {           /* slide the window every minute */
                    t0 = t;
                    pos0 = pos;
                }
            }
        }
    }

    /* Shutdown: audio has faded out; ramp the DC level down to 0 V. */
    dc_ramp(128.0f, 0.0f, CONFIG_AY_STARTUP_RAMP_MS);
    vTaskDelay(pdMS_TO_TICKS(2 + 1000 * CONFIG_AY_DMA_DESC_NUM * FRAMES / SR));    /* let the DMA drain */
    dac_continuous_disable(s_dac);
    if (wdt) {
        esp_task_wdt_delete(NULL);
    }
    atomic_store_explicit(&g_ay.shutdown_done, 1u, memory_order_release);
    vTaskSuspend(NULL);
}

void audio_shutdown(uint32_t timeout_ms)
{
    atomic_store_explicit(&g_ay.shutdown_req, 1u, memory_order_release);
    if (xTaskGetSchedulerState() != taskSCHEDULER_RUNNING) {
        return;
    }
    TickType_t start = xTaskGetTickCount();
    while (!atomic_load_explicit(&g_ay.shutdown_done, memory_order_acquire)) {
        if ((xTaskGetTickCount() - start) > pdMS_TO_TICKS(timeout_ms)) {
            break;
        }
        vTaskDelay(1);
    }
}
