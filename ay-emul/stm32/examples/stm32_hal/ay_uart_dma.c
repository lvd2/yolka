/*
 * ay_uart_dma.c: see ay_uart_dma.h.
 *
 * Two TX buffers: while DMA sends one, new frames are appended to the other.
 * When DMA completes, the TX-complete callback swaps them and restarts DMA if
 * the other buffer has data. Buffer bookkeeping runs with interrupts masked
 * (PRIMASK), so ay_uart_dma_write() may be called from the main loop and from
 * ISRs.
 *
 * On STM32F7/H7 with D-cache enabled, put the buffers in non-cacheable RAM or
 * clean the cache before HAL_UART_Transmit_DMA. F1/F4 have no D-cache.
 */
#include "ay_uart_dma.h"

#include <string.h>

#include "ay_link.h"

#ifndef AY_UART_DMA_HAL_CALLBACKS
#define AY_UART_DMA_HAL_CALLBACKS 1
#endif

#define NONE 0xFFu

static UART_HandleTypeDef *s_huart;
static uint8_t s_buf[2][AY_UART_DMA_BUF_SIZE];
static volatile uint16_t s_fill[2];
static volatile uint8_t s_filling;          /* buffer that collects new frames */
static volatile uint8_t s_active = NONE;    /* buffer being sent by DMA */
static uint8_t s_rx_byte;

static void rx_arm(void)
{
    (void)HAL_UART_Receive_IT(s_huart, &s_rx_byte, 1);
}

void ay_uart_dma_init(UART_HandleTypeDef *huart)
{
    s_huart = huart;
    s_fill[0] = s_fill[1] = 0;
    s_filling = 0;
    s_active = NONE;
    rx_arm();
}

/* Interrupts must be masked by the caller. */
static void kick(void)
{
    uint8_t f = s_filling;
    if (s_active != NONE || s_fill[f] == 0) {
        return;
    }
    s_active = f;
    s_filling = (uint8_t)(f ^ 1u);
    s_fill[s_filling] = 0;
    if (HAL_UART_Transmit_DMA(s_huart, s_buf[f], s_fill[f]) != HAL_OK) {
        s_active = NONE;                    /* busy/error: drop this buffer */
    }
}

int ay_uart_dma_write(void *user, const uint8_t *data, size_t len)
{
    (void)user;
    if (s_huart == NULL || len > AY_UART_DMA_BUF_SIZE) {
        return -1;
    }
    const int in_isr = (__get_IPSR() != 0u);
    for (;;) {
        uint32_t primask = __get_PRIMASK();
        __disable_irq();
        uint8_t f = s_filling;
        if ((size_t)s_fill[f] + len <= AY_UART_DMA_BUF_SIZE) {
            memcpy(&s_buf[f][s_fill[f]], data, len);
            s_fill[f] = (uint16_t)(s_fill[f] + len);
            kick();
            __set_PRIMASK(primask);
            return 0;
        }
        __set_PRIMASK(primask);
        if (in_isr || primask) {
            return -1;                      /* cannot wait here: the TX-complete IRQ must run */
        }
        /* thread mode: wait for the DMA to finish the other buffer */
    }
}

void ay_uart_dma_on_tx_complete(UART_HandleTypeDef *huart)
{
    if (huart != s_huart) {
        return;
    }
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    s_active = NONE;
    kick();
    __set_PRIMASK(primask);
}

void ay_uart_dma_on_rx_complete(UART_HandleTypeDef *huart)
{
    if (huart != s_huart) {
        return;
    }
    ay_link_rx_byte(s_rx_byte);
    rx_arm();
}

void ay_uart_dma_on_error(UART_HandleTypeDef *huart)
{
    if (huart != s_huart) {
        return;
    }
    /* overrun/noise on RX: drop any half reply and restart reception. A TX
     * DMA error also ends here; release the buffer so later frames can go. */
    ay_link_rx_idle();
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    if (huart->gState == HAL_UART_STATE_READY) {
        s_active = NONE;
        kick();
    }
    __set_PRIMASK(primask);
    rx_arm();
}

#if AY_UART_DMA_HAL_CALLBACKS
void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart)
{
    ay_uart_dma_on_tx_complete(huart);
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    ay_uart_dma_on_rx_complete(huart);
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    ay_uart_dma_on_error(huart);
}
#endif
