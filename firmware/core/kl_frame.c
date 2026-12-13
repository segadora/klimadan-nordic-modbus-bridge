#include "kl_frame.h"

#include <string.h>

enum { S_ADDR, S_CMD, S_LEN, S_PAYLOAD, S_CRC_LO, S_CRC_HI };

uint16_t kl_crc16(const uint8_t *d, size_t n)
{
    uint16_t crc = 0xFFFFu;

    for (size_t i = 0; i < n; i++) {
        crc ^= d[i];
        for (int k = 0; k < 8; k++) {
            crc = (crc & 1u) ? (uint16_t)((crc >> 1) ^ 0xA001u) : (uint16_t)(crc >> 1);
        }
    }
    return crc;
}

size_t kl_frame_encode(uint8_t *out, size_t cap, uint8_t addr, uint8_t cmd,
                       const uint8_t *p, uint8_t len)
{
    size_t n = (size_t)len + KL_OVERHEAD;
    uint16_t crc;

    if (cap < n || (len && !p)) {
        return 0;
    }
    out[0] = addr;
    out[1] = cmd;
    out[2] = len;
    if (len) {
        memcpy(out + 3, p, len);
    }
    crc = kl_crc16(out, (size_t)len + 3u);
    out[3 + len] = (uint8_t)(crc & 0xFFu);
    out[4 + len] = (uint8_t)(crc >> 8);
    return n;
}

void kl_parser_init(struct kl_parser *ps)
{
    memset(ps, 0, sizeof *ps);
}

int kl_parser_busy(const struct kl_parser *ps)
{
    return ps->state != S_ADDR;
}

static void restart(struct kl_parser *ps)
{
    ps->state = S_ADDR;
    ps->raw_len = 0;
}

enum kl_pres kl_parser_feed(struct kl_parser *ps, uint8_t b, uint64_t now_us)
{
    if (ps->state != S_ADDR && now_us - ps->last_us > KL_GAP_US) {
        ps->junk += ps->raw_len;
        restart(ps);
    }
    ps->last_us = now_us;
    if (ps->state == S_ADDR) {
        ps->raw_len = 0; /* the previous frame's raw bytes were valid until now */
    }
    if (ps->raw_len < sizeof ps->raw) {
        ps->raw[ps->raw_len++] = b;
    }

    switch (ps->state) {
    case S_ADDR:
        if (b != KL_ADDR_BOARD && b != KL_ADDR_TFT) {
            ps->junk++;
            return KL_P_NONE;
        }
        ps->f.addr = b;
        ps->state = S_CMD;
        break;
    case S_CMD:
        ps->f.cmd = b;
        ps->state = S_LEN;
        break;
    case S_LEN:
        ps->f.len = b;
        ps->pos = 0;
        ps->state = b ? S_PAYLOAD : S_CRC_LO;
        break;
    case S_PAYLOAD:
        ps->f.p[ps->pos++] = b;
        if (ps->pos >= ps->f.len) {
            ps->state = S_CRC_LO;
        }
        break;
    case S_CRC_LO:
        ps->crc = b;
        ps->state = S_CRC_HI;
        break;
    case S_CRC_HI: {
        uint16_t want = kl_crc16(ps->raw, (size_t)ps->f.len + 3u);
        ps->crc |= (uint16_t)(b << 8);
        ps->state = S_ADDR;
        /* raw_len stays valid until the next byte so the caller can log it */
        return ps->crc == want ? KL_P_FRAME : KL_P_BAD_CRC;
    }
    default:
        restart(ps);
        break;
    }
    return KL_P_NONE;
}
