/*
 * 50 Hz register-dump player for STM32 HAL. It sends one FRAME per timer tick.
 *
 * The dump is in flash (demo_song.h, or one you make with
 *   python3 tools/ay_host.py export-c song.ym song.h
 * ): 14 bytes per frame, R0..R13. R13 = 0xFF means "R13 not written in this
 * frame", so the envelope is not restarted.
 *
 * CubeMX setup (STM32F4 example, 84 MHz APB1 timer clock):
 *   TIM6: Prescaler 8399, Period 199  -> 84 MHz / 8400 / 200 = 50 Hz, update IRQ on
 *   (STM32F1 at 72 MHz: Prescaler 7199, Period 199)
 *   USART2: 921600 8N1, TX DMA (normal), global IRQ on
 *
 * main.c:
 *   #include "ay_player_50hz.h" is not needed; just declare
 *       void ay_player_start(void);  void ay_player_poll(void);
 *   then after MX_..._Init():
 *       ay_player_start();
 *       while (1) { ay_player_poll(); }
 *
 * This file defines HAL_TIM_PeriodElapsedCallback. If your project already
 * has one, call ay_player_tick() from it instead and build with
 * -DAY_PLAYER_DEFINE_TIM_CALLBACK=0.
 */
#include <string.h>

#include "main.h"
#include "ay_link.h"
#include "ay_uart_dma.h"
#include "demo_song.h"

#ifndef AY_PLAYER_DEFINE_TIM_CALLBACK
#define AY_PLAYER_DEFINE_TIM_CALLBACK 1
#endif

extern UART_HandleTypeDef huart2;           /* link to the ESP32 */
extern TIM_HandleTypeDef htim6;             /* 50 Hz tick */

#define AY_UART     (&huart2)
#define AY_TIM      (&htim6)

static volatile uint32_t s_frame;
static volatile uint32_t s_dropped;         /* frames the TX buffer could not take */
static volatile uint32_t s_ping_due;

void ay_player_tick(void);

/* Last status reply: look at it in the debugger, or print it over a debug UART. */
ay_status_t g_ay_status;
volatile uint32_t g_ay_status_count;

static void on_status(void *user, const ay_status_t *st)
{
    (void)user;
    g_ay_status = *st;
    g_ay_status_count++;
}

void ay_player_start(void)
{
    ay_uart_dma_init(AY_UART);
    ay_link_init(ay_uart_dma_write, NULL);
    ay_link_set_status_cb(on_status, NULL);

    ay_reset();
    ay_config(AY_DEMO_SONG_CLOCK, AY_CHIP_AY, AY_STEREO_ABC, 255);
    s_frame = 0;
    HAL_TIM_Base_Start_IT(AY_TIM);
}

/* Timer ISR context: one frame per tick, never blocks. */
void ay_player_tick(void)
{
    const uint8_t *row = ay_demo_song[s_frame];
    uint8_t regs[14];
    memcpy(regs, row, 14);
    int r13_written = (row[13] != 0xFFu);
    if (!r13_written) {
        regs[13] = 0;                       /* ignored by the device when not flagged */
    }
    if (ay_frame(regs, r13_written) != AY_LINK_OK) {
        s_dropped++;
    }
    if (++s_frame >= AY_DEMO_SONG_FRAMES) {
        s_frame = AY_DEMO_SONG_LOOP_FRAME;
        s_ping_due = 1;                     /* once per loop: ask for a status reply */
    }
}

/* Main-loop context. */
void ay_player_poll(void)
{
    if (s_ping_due) {
        s_ping_due = 0;
        ay_ping();
    }
}

void ay_player_stop(void)
{
    HAL_TIM_Base_Stop_IT(AY_TIM);
    ay_reset();                             /* device fades out and silences all channels */
}

#if AY_PLAYER_DEFINE_TIM_CALLBACK
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    if (htim == AY_TIM) {
        ay_player_tick();
    }
}
#endif
