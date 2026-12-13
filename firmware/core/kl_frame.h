/* RS485 frame layer of the TFT <-> bottom-board link.
 *
 *   addr cmd len payload[len] crc_lo crc_hi
 *
 * Spec: klimadan-firmware docs/rs485_protocol.md §2. CRC-16/MODBUS over addr..payload,
 * sent low byte first. 'B' (0x42) = TFT -> bottom board, 'T' (0x54) = bottom board -> TFT.
 *
 * Unlike the TFT, which only listens for 'T', this parser accepts both addresses: the
 * bridge sees both directions. It drops a partial frame after a gap in the byte stream,
 * so a false start on a stray 0x42/0x54 cannot swallow the next real frame. */
#ifndef KL_FRAME_H
#define KL_FRAME_H

#include <stddef.h>
#include <stdint.h>

#define KL_ADDR_BOARD 0x42u /* 'B': frames to the bottom board (sent by the TFT or us) */
#define KL_ADDR_TFT   0x54u /* 'T': frames from the bottom board */

#define KL_MAX_PAYLOAD 255u
#define KL_OVERHEAD    5u
#define KL_FRAME_MAX   (KL_MAX_PAYLOAD + KL_OVERHEAD)

/* At 115200 baud a byte takes 87 us and frames go out back to back; the ESP32 UART
 * hands bytes over in chunks about 1 ms apart. Frames on the bus are separated by
 * >= ~2 ms (docs §6: reply after ~10 ms, poll every ~120 ms). */
#define KL_GAP_US 5000u

struct kl_frame {
    uint8_t addr;
    uint8_t cmd;
    uint8_t len;
    uint8_t p[KL_MAX_PAYLOAD];
};

enum kl_pres {
    KL_P_NONE,    /* byte consumed */
    KL_P_FRAME,   /* *out holds a complete frame with a good CRC */
    KL_P_BAD_CRC, /* a complete frame with a wrong CRC was dropped */
};

struct kl_parser {
    uint8_t state;
    uint16_t pos;
    uint16_t crc;
    uint64_t last_us;
    uint32_t junk;            /* bytes discarded outside frames (statistics) */
    struct kl_frame f;
    uint8_t raw[KL_FRAME_MAX]; /* the frame as received, for the bus log */
    uint16_t raw_len;
};

uint16_t kl_crc16(const uint8_t *d, size_t n);

/* Encode a frame into out (cap >= len + KL_OVERHEAD); returns its length or 0. */
size_t kl_frame_encode(uint8_t *out, size_t cap, uint8_t addr, uint8_t cmd,
                       const uint8_t *p, uint8_t len);

void kl_parser_init(struct kl_parser *ps);
/* Feed one byte received at now_us. On KL_P_FRAME the frame is in ps->f and the raw
 * bytes in ps->raw / ps->raw_len (also valid for KL_P_BAD_CRC). */
enum kl_pres kl_parser_feed(struct kl_parser *ps, uint8_t b, uint64_t now_us);
/* Non-zero while a frame is partly received. */
int kl_parser_busy(const struct kl_parser *ps);

#endif
