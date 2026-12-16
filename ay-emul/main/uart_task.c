/*
 * uart_task.c: host link. Runs on core 0.
 *
 * Reads the UART driver's event queue and feeds the byte-wise ay_proto
 * parser. ay_cmd.c turns frames into events in the lock-free ring (or into the
 * RESET / CONFIG mailboxes) and answers PING with a status frame.
 */
#include "uart_task.h"

#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "sdkconfig.h"

#include "audio_task.h"
#include "ay_cmd.h"
#include "ay_proto.h"
#include "ay_shared.h"

static const char *TAG = "uart_rx";

#define PORT            ((uart_port_t)CONFIG_AY_UART_PORT)
#define RX_BUF_SIZE     4096
#define TX_BUF_SIZE     512
#define EVT_QUEUE_LEN   32
#define READ_CHUNK      256

static QueueHandle_t s_queue;
static ay_parser_t s_parser;

static void reply(void *ctx, const uint8_t *frame, size_t len)
{
    (void)ctx;
    uart_write_bytes(PORT, frame, len);         /* copied into the driver's TX ring buffer */
}

/* ------------------------------------------------------------ task */

static void uart_setup(void)
{
    const uart_config_t cfg = {
        .baud_rate = CONFIG_AY_UART_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    /* Installed from this task, so the UART ISR is allocated on core 0 too. */
    ESP_ERROR_CHECK(uart_driver_install(PORT, RX_BUF_SIZE, TX_BUF_SIZE, EVT_QUEUE_LEN, &s_queue, 0));
    ESP_ERROR_CHECK(uart_param_config(PORT, &cfg));
    ESP_ERROR_CHECK(uart_set_pin(PORT, CONFIG_AY_UART_TX_GPIO, CONFIG_AY_UART_RX_GPIO,
                                 UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
    /* Keep RX idle-high if the host is unplugged (avoids junk/framing errors). */
    gpio_pullup_en((gpio_num_t)CONFIG_AY_UART_RX_GPIO);
    /* Deliver data quickly: RX timeout of 2 symbol times, FIFO threshold 32 bytes. */
    ESP_ERROR_CHECK(uart_set_rx_timeout(PORT, 2));
    ESP_ERROR_CHECK(uart_set_rx_full_threshold(PORT, 32));

    uint32_t actual = 0;
    uart_get_baudrate(PORT, &actual);
    ESP_LOGI(TAG, "UART%d: %d baud (actual %u), RX=GPIO%d TX=GPIO%d", PORT, CONFIG_AY_UART_BAUD,
             (unsigned)actual, CONFIG_AY_UART_RX_GPIO, CONFIG_AY_UART_TX_GPIO);
}

static void drain_rx(void)
{
    static uint8_t buf[READ_CHUNK];
    size_t avail = 0;
    uart_get_buffered_data_len(PORT, &avail);
    while (avail > 0) {
        int n = uart_read_bytes(PORT, buf, avail < sizeof(buf) ? avail : sizeof(buf), 0);
        if (n <= 0) {
            break;
        }
        ay_parser_feed(&s_parser, buf, (size_t)n);
        avail -= (size_t)n;
    }
}

void uart_rx_task(void *arg)
{
    (void)arg;
    ay_cmd_init(audio_sample_rate(), reply, NULL);
    ay_parser_init(&s_parser, ay_cmd_on_frame, ay_cmd_on_error, NULL);
    ay_parser_set_header_check(&s_parser, ay_cmd_header_ok);
    uart_setup();

#if CONFIG_AY_UART_IDLE_FLUSH_MS > 0
    const TickType_t wait = pdMS_TO_TICKS(CONFIG_AY_UART_IDLE_FLUSH_MS) ? pdMS_TO_TICKS(CONFIG_AY_UART_IDLE_FLUSH_MS) : 1;
#else
    const TickType_t wait = portMAX_DELAY;
#endif

    for (;;) {
        uart_event_t e;
        if (xQueueReceive(s_queue, &e, wait) != pdTRUE) {
            ay_parser_flush(&s_parser);     /* line idle: drop a half frame, rescan its bytes */
            continue;
        }
        switch (e.type) {
        case UART_DATA:
            drain_rx();
            break;
        case UART_FIFO_OVF:
        case UART_BUFFER_FULL:
            /* Bytes were lost: whatever is buffered no longer forms a clean stream. */
            ay_count(&g_ay.err_uart);
            uart_flush_input(PORT);
            xQueueReset(s_queue);
            ay_parser_reset(&s_parser);
            break;
        case UART_FRAME_ERR:
        case UART_PARITY_ERR:
            ay_count(&g_ay.err_uart);
            break;
        default:
            break;      /* UART_BREAK, UART_PATTERN_DET, ... */
        }
    }
}
