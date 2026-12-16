/*
 * io_ports.c: optional mirroring of the AY I/O ports (R14/R15) to GPIOs.
 */
#include "io_ports.h"

#include "sdkconfig.h"

#if CONFIG_AY_IO_MIRROR

#include <stdbool.h>
#include <stdlib.h>

#include "driver/gpio.h"
#include "esp_log.h"

static const char *TAG = "io_ports";

#define NPORTS 2

static int8_t s_pins[NPORTS][8];            /* -1 = not mirrored */
static bool   s_out[NPORTS];                /* current direction */
static uint8_t s_val[NPORTS];               /* current output value */
static bool   s_valid;

static bool pin_allowed(int pin)
{
    if (pin < 0 || pin > 33) {
        return false;                       /* 34..39 are input only */
    }
    if (pin == 16 || pin == 17 || pin == 25 || pin == 26) {
        return false;                       /* UART link and DAC outputs */
    }
    if (pin == CONFIG_AY_UART_RX_GPIO || pin == CONFIG_AY_UART_TX_GPIO) {
        return false;
    }
    if (pin >= 6 && pin <= 11) {
        return false;                       /* SPI flash */
    }
    if (pin == 20 || pin == 24 || pin == 28 || pin == 29 || pin == 30 || pin == 31) {
        return false;                       /* not bonded out on ESP32 */
    }
    return true;
}

static void parse_list(const char *list, int8_t out[8], char port)
{
    const char *p = list;
    for (int bit = 0; bit < 8; bit++) {
        out[bit] = -1;
        if (p == NULL || *p == '\0') {
            continue;
        }
        char *end = NULL;
        long v = strtol(p, &end, 10);
        if (end == p) {
            ESP_LOGW(TAG, "port %c: cannot parse \"%s\"", port, p);
            p = NULL;
            continue;
        }
        if (v >= 0) {
            if (pin_allowed((int)v)) {
                out[bit] = (int8_t)v;
            } else {
                ESP_LOGW(TAG, "port %c bit %d: GPIO%ld refused (reserved or input-only)", port, bit, v);
            }
        }
        p = (*end == ',') ? end + 1 : end;
    }
}

void io_ports_init(void)
{
    parse_list(CONFIG_AY_IOA_GPIOS, s_pins[0], 'A');
#if CONFIG_AY_PACKAGE_8910
    parse_list(CONFIG_AY_IOB_GPIOS, s_pins[1], 'B');
#else
    for (int bit = 0; bit < 8; bit++) {
        s_pins[1][bit] = -1;                /* AY-3-8912: no port B */
    }
#endif
    for (int port = 0; port < NPORTS; port++) {
        for (int bit = 0; bit < 8; bit++) {
            int pin = s_pins[port][bit];
            if (pin < 0) {
                continue;
            }
            gpio_reset_pin((gpio_num_t)pin);
            gpio_set_direction((gpio_num_t)pin, GPIO_MODE_INPUT);
            ESP_LOGI(TAG, "port %c bit %d -> GPIO%d", 'A' + port, bit, pin);
        }
        s_out[port] = false;
        s_val[port] = 0;
    }
    s_valid = true;
}

static void apply_port(int port, bool out, uint8_t val)
{
    if (out != s_out[port]) {
        for (int bit = 0; bit < 8; bit++) {
            int pin = s_pins[port][bit];
            if (pin >= 0) {
                if (out) {
                    gpio_set_level((gpio_num_t)pin, (val >> bit) & 1u);
                }
                gpio_set_direction((gpio_num_t)pin, out ? GPIO_MODE_OUTPUT : GPIO_MODE_INPUT);
            }
        }
        s_out[port] = out;
        s_val[port] = val;
        return;
    }
    if (out && val != s_val[port]) {
        uint8_t diff = val ^ s_val[port];
        for (int bit = 0; bit < 8; bit++) {
            int pin = s_pins[port][bit];
            if (pin >= 0 && ((diff >> bit) & 1u)) {
                gpio_set_level((gpio_num_t)pin, (val >> bit) & 1u);
            }
        }
        s_val[port] = val;
    }
}

void io_ports_apply(uint8_t r7, uint8_t r14, uint8_t r15)
{
    if (!s_valid) {
        return;
    }
    apply_port(0, (r7 & 0x40u) != 0, r14);
    apply_port(1, (r7 & 0x80u) != 0, r15);
}

#else /* !CONFIG_AY_IO_MIRROR */

void io_ports_init(void)
{
}

void io_ports_apply(uint8_t r7, uint8_t r14, uint8_t r15)
{
    (void)r7;
    (void)r14;
    (void)r15;
}

#endif
