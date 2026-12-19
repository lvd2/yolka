/*
 * ay_cmd: turns parsed host frames into ring events / RESET / CONFIG and
 * builds the PING status reply. Producer side of ay_shared.h.
 * Portable (no ESP-IDF headers). Used by uart_task.c and the PC tests.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "ay_proto.h"

/* Sends one complete frame (sync..crc) back to the host. */
typedef void (*ay_cmd_reply_fn_t)(void *ctx, const uint8_t *frame, size_t len);

void ay_cmd_init(uint32_t sample_rate, ay_cmd_reply_fn_t reply, void *reply_ctx);

/* Install these on the ay_proto parser (ctx is ignored). */
void ay_cmd_on_frame(void *ctx, uint8_t cmd, const uint8_t *payload, uint8_t len);
void ay_cmd_on_error(void *ctx, ay_parse_err_t err);
int  ay_cmd_header_ok(void *ctx, uint8_t cmd, uint8_t len);

void ay_cmd_build_status(ay_status_t *st);
