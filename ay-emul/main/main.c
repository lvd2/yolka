/*
 * AY-3-8910/8912 (and YM2149) emulator for the classic ESP32.
 *
 *   core 0: uart_rx_task  - UART2 -> ay_proto parser -> lock-free event ring
 *   core 1: audio_task    - ring -> ayumi -> 8-bit noise-shaped -> DAC (DMA)
 *
 * app_main only starts the tasks, then prints statistics now and then.
 */
#include <inttypes.h>
#include <stdio.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_system.h"
#include "sdkconfig.h"

#include "audio_task.h"
#include "ay_shared.h"
#include "io_ports.h"
#include "uart_task.h"

#if !CONFIG_IDF_TARGET_ESP32
#error "This firmware needs the classic ESP32 (the only one with DAC + I2S0 DMA as used here)"
#endif

static const char *TAG = "ay_emul";

#define AUDIO_TASK_STACK    4096
#define AUDIO_TASK_PRIO     (configMAX_PRIORITIES - 2)
#define UART_TASK_STACK     4096
#define UART_TASK_PRIO      12

static void shutdown_handler(void)
{
    /* esp_restart(): fade out and ramp the DAC to 0 V first, so there's no pop. */
    audio_shutdown(CONFIG_AY_STARTUP_RAMP_MS + 200);
}

static void log_stats(void)
{
    unsigned rate = atomic_load(&g_ay.measured_rate_centihz);
    unsigned load = atomic_load(&g_ay.render_load_permille);
    ESP_LOGI(TAG,
             "rate %u.%02u Hz (target %u) | core1 render %u.%u%% | frames %u | crc %u len %u cmd %u uart %u "
             "ring_full %u late %u dac %u | ring %u/%u",
             rate / 100, rate % 100, (unsigned)audio_sample_rate(), load / 10, load % 10,
             atomic_load(&g_ay.frames_ok), atomic_load(&g_ay.err_crc), atomic_load(&g_ay.err_len),
             atomic_load(&g_ay.err_cmd), atomic_load(&g_ay.err_uart), atomic_load(&g_ay.err_ring_full),
             atomic_load(&g_ay.err_late), atomic_load(&g_ay.err_dac), ay_ring_fill(), AY_RING_SIZE);
}

void app_main(void)
{
    ESP_LOGI(TAG, "AY emulator fw %d.%d.%d, %d Hz, block %d, %d DMA desc, UART %d baud",
             AY_FW_VERSION_MAJOR, AY_FW_VERSION_MINOR, AY_FW_VERSION_PATCH, CONFIG_AY_SAMPLE_RATE,
             CONFIG_AY_BLOCK_FRAMES, CONFIG_AY_DMA_DESC_NUM, CONFIG_AY_UART_BAUD);

    uint8_t chip = 0, stereo = 0;
#if CONFIG_AY_DEFAULT_CHIP_YM
    chip = 1;
#endif
#if CONFIG_AY_DEFAULT_STEREO_ACB
    stereo = 1;
#elif CONFIG_AY_DEFAULT_STEREO_MONO
    stereo = 2;
#endif
    ay_shared_init(CONFIG_AY_DEFAULT_CLOCK_HZ, chip, stereo, CONFIG_AY_DEFAULT_VOLUME);
    io_ports_init();

    BaseType_t ok;
    ok = xTaskCreatePinnedToCore(audio_task, "audio", AUDIO_TASK_STACK, NULL, AUDIO_TASK_PRIO, NULL, 1);
    configASSERT(ok == pdPASS);
    ok = xTaskCreatePinnedToCore(uart_rx_task, "uart_rx", UART_TASK_STACK, NULL, UART_TASK_PRIO, NULL, 0);
    configASSERT(ok == pdPASS);
    ESP_ERROR_CHECK(esp_register_shutdown_handler(shutdown_handler));

    /* Check the real output rate once it has been measured (about 3 s after start). */
    vTaskDelay(pdMS_TO_TICKS(CONFIG_AY_STARTUP_RAMP_MS + 4000));
    unsigned rate = atomic_load(&g_ay.measured_rate_centihz);
    double err = rate ? (rate / 100.0 - CONFIG_AY_SAMPLE_RATE) / CONFIG_AY_SAMPLE_RATE : 0;
    if (rate == 0) {
        ESP_LOGW(TAG, "sample rate not measured yet");
    } else if (err > 0.01 || err < -0.01) {
        ESP_LOGE(TAG, "measured %u.%02u Hz, expected %d Hz: check AY_DAC_FREQ_IS_PER_CHANNEL",
                 rate / 100, rate % 100, CONFIG_AY_SAMPLE_RATE);
    } else {
        ESP_LOGI(TAG, "measured output rate %u.%02u Hz (%+.0f ppm, window still short)", rate / 100, rate % 100,
                 err * 1e6);
    }

#if CONFIG_AY_STATS_LOG_INTERVAL_S > 0
    for (;;) {
        log_stats();
        vTaskDelay(pdMS_TO_TICKS(CONFIG_AY_STATS_LOG_INTERVAL_S * 1000));
    }
#else
    (void)log_stats;
#endif
}
