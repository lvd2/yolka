/*
 * ay_proto: framing, CRC, parser and status codec for the AY/YM-over-UART link.
 *
 * Portable C99. No dynamic memory, no platform headers. It is shared by
 * the ESP32 firmware, the STM32 sender library (ay_link) and the PC unit tests.
 *
 * Frame:  0xAA | CMD | LEN | PAYLOAD[LEN] | CRC8
 *   CRC8: polynomial 0x07, init 0x00, no reflection, no final XOR,
 *         computed over CMD, LEN and PAYLOAD. LEN <= 64.
 *   All multi-byte fields are little-endian.
 *   Device -> host replies use CMD | 0x80.
 */
#ifndef AY_PROTO_H
#define AY_PROTO_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AY_PROTO_VERSION        1u

#define AY_PROTO_SYNC           0xAAu
#define AY_PROTO_MAX_PAYLOAD    64u
#define AY_PROTO_OVERHEAD       4u      /* sync + cmd + len + crc */
#define AY_PROTO_MAX_FRAME      (AY_PROTO_MAX_PAYLOAD + AY_PROTO_OVERHEAD)

/* Host -> device commands */
#define AY_CMD_WRITE_REGS       0x01u   /* n x (reg, value), applied as soon as possible */
#define AY_CMD_WRITE_REGS_AT    0x02u   /* u16 delay_samples, n x (reg, value), delta timeline */
#define AY_CMD_FRAME            0x03u   /* R0..R13 (14 bytes) + flags */
#define AY_CMD_RESET            0x04u   /* no payload */
#define AY_CMD_CONFIG           0x05u   /* u32 clock_hz, u8 chip, u8 stereo, u8 master_volume */
#define AY_CMD_PING             0x06u   /* no payload; device answers with a status reply */

#define AY_CMD_REPLY_FLAG       0x80u
#define AY_CMD_STATUS           (AY_CMD_PING | AY_CMD_REPLY_FLAG)   /* 0x86 */

/* Payload sizes */
#define AY_FRAME_PAYLOAD_LEN    15u     /* 14 regs + flags */
#define AY_FRAME_FLAG_R13       0x01u   /* bit0: R13 was written in this frame */
#define AY_CONFIG_PAYLOAD_LEN   7u
#define AY_WRITE_REGS_MAX_PAIRS     (AY_PROTO_MAX_PAYLOAD / 2u)          /* 32 */
#define AY_WRITE_REGS_AT_MAX_PAIRS  ((AY_PROTO_MAX_PAYLOAD - 2u) / 2u)   /* 31 */

/* CONFIG fields */
#define AY_CHIP_AY              0u
#define AY_CHIP_YM              1u
#define AY_STEREO_ABC           0u
#define AY_STEREO_ACB           1u
#define AY_STEREO_MONO          2u

/* ---- little-endian helpers ---- */
static inline void ay_put_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}
static inline void ay_put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}
static inline uint16_t ay_get_u16(const uint8_t *p)
{
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}
static inline uint32_t ay_get_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* ---- CRC-8 (poly 0x07, init 0x00; "CRC-8/SMBUS"; check("123456789") = 0xF4) ---- */
uint8_t ay_crc8_update(uint8_t crc, uint8_t byte);
uint8_t ay_crc8(uint8_t crc, const uint8_t *data, size_t len);

/*
 * Build a frame into out[]. Returns the frame length (len + 4), or 0 if
 * len > AY_PROTO_MAX_PAYLOAD, out_size is too small, or payload is NULL
 * while len > 0.
 */
size_t ay_proto_encode(uint8_t *out, size_t out_size, uint8_t cmd,
                       const uint8_t *payload, size_t len);

/* ---- byte-wise parser with resynchronisation ---- */
typedef enum {
    AY_PARSE_ERR_CRC = 1,   /* complete frame, wrong CRC */
    AY_PARSE_ERR_LEN = 2,   /* LEN > AY_PROTO_MAX_PAYLOAD, or rejected by the header check */
    AY_PARSE_ERR_TRUNC = 3, /* ay_parser_flush() dropped a partial frame (line went idle) */
} ay_parse_err_t;

/* payload points into the parser and is only valid during the callback. */
typedef void (*ay_frame_cb_t)(void *ctx, uint8_t cmd, const uint8_t *payload, uint8_t len);
typedef void (*ay_error_cb_t)(void *ctx, ay_parse_err_t err);
/*
 * Optional header check, called once CMD and LEN are known. Return 0 to
 * reject the header at once (unknown command or a length that command can
 * never have). This makes resync much faster: a false 0xAA inside the data
 * is usually rejected at its 3rd byte instead of swallowing up to 67 bytes.
 */
typedef int (*ay_header_cb_t)(void *ctx, uint8_t cmd, uint8_t len);

typedef struct {
    uint8_t state;
    uint8_t len;
    uint8_t crc;
    uint8_t raw_len;                        /* bytes of the current frame in raw[] */
    uint8_t raw[AY_PROTO_MAX_FRAME];        /* current frame, starting at the sync byte */
    ay_frame_cb_t on_frame;
    ay_error_cb_t on_error;                 /* may be NULL */
    ay_header_cb_t check_header;            /* may be NULL (accept any CMD, LEN <= 64) */
    void *ctx;
    uint32_t skipped;                       /* bytes discarded while hunting for a sync */
} ay_parser_t;

void ay_parser_init(ay_parser_t *p, ay_frame_cb_t on_frame, ay_error_cb_t on_error, void *ctx);
/* Install (or clear with NULL) the optional header check. */
void ay_parser_set_header_check(ay_parser_t *p, ay_header_cb_t check_header);
/* Forget any partial frame (e.g. after a UART overrun). Keeps the callbacks. */
void ay_parser_reset(ay_parser_t *p);
/*
 * Feed received bytes. Callbacks run synchronously from inside this call
 * and must not call ay_parser_feed() on the same parser.
 * Resync: after a bad CRC or an impossible LEN, the frame is dropped and
 * every byte after its sync byte is scanned again for the next 0xAA. So a
 * good frame that starts inside a corrupted one is not lost.
 */
void ay_parser_feed(ay_parser_t *p, const uint8_t *data, size_t len);
/*
 * Call when the line has been idle for a while (e.g. 20-50 ms). If a frame
 * is half received, it is dropped (AY_PARSE_ERR_TRUNC) and its bytes are
 * rescanned, so a good frame hidden behind a false sync byte is delivered
 * now instead of when more data arrives. Does nothing if no frame is in
 * progress.
 */
void ay_parser_flush(ay_parser_t *p);
/* Device-side header rule for host->device commands (CMD 0x01..0x06). */
int ay_proto_device_header_ok(uint8_t cmd, uint8_t len);

/* ---- status reply (payload of AY_CMD_STATUS) ---- */
typedef struct {
    uint8_t  proto_version;
    uint8_t  fw_major, fw_minor, fw_patch;
    uint32_t sample_rate_hz;            /* configured per-channel output rate */
    uint32_t measured_rate_centihz;     /* measured per-channel rate x100, 0 = not measured yet */
    uint32_t err_crc;                   /* frames with bad CRC */
    uint32_t err_len;                   /* impossible LEN byte */
    uint32_t err_cmd;                   /* unknown command / malformed payload */
    uint32_t err_uart;                  /* UART HW FIFO overflow, ring-buffer overflow, framing errors */
    uint32_t err_ring_full;             /* commands dropped because the event ring was full */
    uint32_t err_late;                  /* timestamped writes applied late */
    uint32_t err_dac;                   /* DMA underruns / DAC write timeouts */
    uint32_t frames_ok;                 /* frames with good CRC */
    uint16_t ring_fill;                 /* events waiting in the ring */
    uint16_t ring_size;                 /* ring capacity in events */
    uint32_t clock_hz;                  /* emulated chip clock now in use */
    uint8_t  chip;                      /* AY_CHIP_* */
    uint8_t  stereo;                    /* AY_STEREO_* */
    uint8_t  master_volume;
    uint8_t  flags;                     /* AY_STATUS_FLAG_* */
} ay_status_t;

#define AY_STATUS_FLAG_DAC_MONO     0x01u   /* DAC runs in SIMUL (mono) mode */
#define AY_STATUS_FLAG_AY8912       0x02u   /* emulates the AY-3-8912 package (no port B) */
#define AY_STATUS_FLAG_NOISE_SHAPE  0x04u
#define AY_STATUS_FLAG_TPDF         0x08u

#define AY_STATUS_PAYLOAD_LEN       56u

/* Writes AY_STATUS_PAYLOAD_LEN bytes. Returns AY_STATUS_PAYLOAD_LEN. */
size_t ay_status_encode(const ay_status_t *st, uint8_t *out);
/* Returns 0 on success, -1 if len is too short. Longer payloads are accepted (forward compatible). */
int ay_status_decode(const uint8_t *payload, size_t len, ay_status_t *st);

#ifdef __cplusplus
}
#endif

#endif /* AY_PROTO_H */
