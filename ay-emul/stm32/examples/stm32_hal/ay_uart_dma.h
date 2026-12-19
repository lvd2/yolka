/*
 * Double-buffered UART TX (HAL_UART_Transmit_DMA) for ay_link, plus
 * interrupt-driven RX of status replies. For STM32F1/F4 HAL (any family with
 * the standard HAL UART API should work).
 *
 * CubeMX: enable the USART with a TX DMA channel/stream (normal mode, byte
 * width, memory increment) and the USART global interrupt.
 * 8N1, same baud as the ESP32 (921600 by default; 115200 also fine for 50 Hz
 * playback). Wiring: STM32 TX -> ESP32 GPIO16, STM32 RX <- ESP32 GPIO17, GND.
 */
#ifndef AY_UART_DMA_H
#define AY_UART_DMA_H

#include <stddef.h>
#include <stdint.h>

#include "main.h"           /* CubeMX: pulls in stm32fXxx_hal.h */

#ifndef AY_UART_DMA_BUF_SIZE
#define AY_UART_DMA_BUF_SIZE 256u   /* per buffer; must hold the largest frame (68 bytes) */
#endif

void ay_uart_dma_init(UART_HandleTypeDef *huart);

/* ay_link_write_fn. Copies the frame into the filling buffer and starts DMA
 * if idle. In thread mode it waits when both buffers are busy. In an ISR it
 * never waits: it returns -1 (frame dropped) instead. */
int ay_uart_dma_write(void *user, const uint8_t *data, size_t len);

/* Call these from HAL_UART_TxCpltCallback / HAL_UART_RxCpltCallback /
 * HAL_UART_ErrorCallback if your project defines those callbacks already.
 * Otherwise define AY_UART_DMA_HAL_CALLBACKS=1 and this file provides them. */
void ay_uart_dma_on_tx_complete(UART_HandleTypeDef *huart);
void ay_uart_dma_on_rx_complete(UART_HandleTypeDef *huart);
void ay_uart_dma_on_error(UART_HandleTypeDef *huart);

#endif
