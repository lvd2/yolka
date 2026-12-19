#pragma once

/* Host link task: UART -> parser -> event ring. Pin it to core 0. arg is unused. */
void uart_rx_task(void *arg);
