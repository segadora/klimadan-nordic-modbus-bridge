/* Reply decoding. Each case cites its line in docs/rs485_protocol.md §5. */
#include "kl_model.h"

#include <string.h>

#define NEED(n) do { if (len < (unsigned)(n)) return 0; } while (0)

static uint16_t be16(const uint8_t *p)
{
    return (uint16_t)((p[0] << 8) | p[1]);
}

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

void kl_model_init(struct kl_model *m)
{
    memset(m, 0, sizeof *m);
}

const char *kl_status_name(uint8_t s)
{
    /* cloud.md §1.3 d1, the names Home Assistant uses */
    static const char *const names[] = {
        "noConnection", "off", "standby", "varme", "brugsvand",
        "frost", "evuLock", "motionering", "manuel", "pcbTest",
    };
    return s < sizeof names / sizeof names[0] ? names[s] : "unknown";
}

bool kl_alarm_active(const struct kl_model *m, unsigned n)
{
    unsigned g = n + 16u;

    if (n >= KL_ALARMS_MAX) {
        return false;
    }
    return (m->alarm_words[2 + g / 32u] >> (g % 32u)) & 1u;
}

static unsigned setting(struct kl_model *m, uint8_t i, const uint8_t *p, uint64_t now,
                        int *idx)
{
    struct kl_setting *s;

    if (i >= KL_SETTINGS) {
        return 0;
    }
    s = &m->set[i];
    s->v = p[0];
    s->min = p[1];
    s->max = p[2];
    s->type = p[3];
    s->seen_us = now;
    if (idx) {
        *idx = i;
    }
    return KL_CH_SETTING;
}

/* 'A' 01 p: pages 0..4 */
static unsigned on_A(struct kl_model *m, const uint8_t *p, unsigned len, uint64_t now)
{
    NEED(2);
    if (p[0] == 1) {
        switch (p[1]) {
        case 0: /* 5 x u16 -> temp[0..4] */
            NEED(12);
            for (int k = 0; k < 5; k++) {
                m->temp[k] = be16(p + 2 + 2 * k);
            }
            m->seen_us[KL_G_TEMP] = now;
            return KL_CH_VALUES;
        case 1: /* 4 x u16 -> temp[5..8] */
            NEED(10);
            for (int k = 0; k < 4; k++) {
                m->temp[5 + k] = be16(p + 2 + 2 * k);
            }
            m->seen_us[KL_G_TEMP] = now;
            return KL_CH_VALUES;
        case 2: /* 5 x u16 -> refrig[0..4], then u16 -> temp[9] */
            NEED(14);
            for (int k = 0; k < 5; k++) {
                m->refrig[k] = be16(p + 2 + 2 * k);
            }
            m->temp[9] = be16(p + 12);
            m->seen_us[KL_G_REFRIG] = now;
            return KL_CH_VALUES;
        case 3: { /* 6 x u16 -> refrig[5..8], [10], [11] */
            static const uint8_t dst[6] = { 5, 6, 7, 8, 10, 11 };
            NEED(14);
            for (int k = 0; k < 6; k++) {
                m->refrig[dst[k]] = be16(p + 2 + 2 * k);
            }
            m->seen_us[KL_G_PERF] = now;
            return KL_CH_VALUES;
        }
        case 4: { /* 6 x u16 -> refrig[9], [15], [14], [12], [13], [16] */
            static const uint8_t dst[6] = { 9, 15, 14, 12, 13, 16 };
            NEED(14);
            for (int k = 0; k < 6; k++) {
                m->refrig[dst[k]] = be16(p + 2 + 2 * k);
            }
            m->seen_us[KL_G_A0104] = now;
            return KL_CH_VALUES;
        }
        default:
            return 0;
        }
    }
    if (p[0] == 4) { /* 'A' 04 n s: s = 1 sets bit n, clears bit n+4; else reverse */
        NEED(3);
        if (p[1] < 4) {
            uint8_t on = (uint8_t)(1u << p[1]), off = (uint8_t)(1u << (p[1] + 4));
            m->output_bits = p[2] == 1 ? (uint8_t)((m->output_bits | on) & ~off)
                                       : (uint8_t)((m->output_bits | off) & ~on);
            m->seen_us[KL_G_OUTBITS] = now;
            return KL_CH_VALUES;
        }
    }
    return 0;
}

/* 'B' 01 00 x / 01 01 u16 / 01 02 4 x u16 */
static unsigned on_B(struct kl_model *m, const uint8_t *p, unsigned len, uint64_t now)
{
    NEED(3);
    if (p[0] != 1) {
        return 0;
    }
    switch (p[1]) {
    case 0:
        m->io_flags = p[2];
        m->seen_us[KL_G_IOFLAGS] = now;
        return KL_CH_VALUES;
    case 1:
        NEED(4);
        m->output_mask = be16(p + 2);
        m->seen_us[KL_G_OUTMASK] = now;
        return KL_CH_VALUES;
    case 2:
        NEED(10);
        for (int k = 0; k < 4; k++) {
            m->pwm[k] = be16(p + 2 + 2 * k);
        }
        m->seen_us[KL_G_PWM] = now;
        return KL_CH_VALUES;
    default:
        return 0;
    }
}

/* 'C' 00 i u32 / 00 'c' (clear [0..9]) / 0A i u16 */
static unsigned on_C(struct kl_model *m, const uint8_t *p, unsigned len, uint64_t now)
{
    NEED(2);
    if (p[0] == 0) {
        if (p[1] == 'c') {
            memset(m->counters, 0, 10 * sizeof m->counters[0]);
        } else {
            NEED(6);
            if (p[1] >= 20) {
                return 0;
            }
            m->counters[p[1]] = be32(p + 2);
        }
        m->seen_us[KL_G_COUNTERS] = now;
        return KL_CH_VALUES;
    }
    if (p[0] == 0x0A) {
        NEED(4);
        if (p[1] >= 20) {
            return 0;
        }
        m->c10[p[1]] = be16(p + 2);
        m->seen_us[KL_G_C10] = now;
        return KL_CH_VALUES;
    }
    return 0;
}

/* 'D' 01/02/03 i val min max type; 'D' 02 i hi lo for a 16-bit setting; 'D' 64 n u32 */
static unsigned on_D(struct kl_model *m, const uint8_t *p, unsigned len, uint64_t now,
                     int *idx)
{
    NEED(2);
    switch (p[0]) {
    case 1:
    case 3:
        NEED(6);
        return setting(m, p[1], p + 2, now, idx);
    case 2:
        if (len >= 6) {
            return setting(m, p[1], p + 2, now, idx);
        }
        if (len == 4 && p[1] + 1u < KL_SETTINGS) { /* 16-bit echo: no limits in it */
            m->set[p[1]].v = p[2];
            m->set[p[1] + 1].v = p[3];
            if (idx) {
                *idx = p[1];
            }
            return KL_CH_SETTING;
        }
        return 0;
    case 0x64:
        NEED(6);
        if (p[1] >= KL_CALENDARS) { /* 99 = no data */
            return 0;
        }
        m->calendar[p[1]] = be32(p + 2);
        m->seen_us[KL_G_CALENDAR] = now;
        return KL_CH_CALENDAR;
    default:
        return 0;
    }
}

/* 'E' 01 a b c / 'E' 02 ? a b */
static unsigned on_E(struct kl_model *m, const uint8_t *p, unsigned len, uint64_t now)
{
    NEED(1);
    if (p[0] == 1) {
        NEED(4);
        m->op_status = p[1];
        m->status_aux1 = p[2];
        m->status_aux2 = p[3];
    } else if (p[0] == 2) {
        NEED(4);
        m->op_status = p[2];
        m->status_aux1 = p[3];
    } else {
        return 0;
    }
    m->seen_us[KL_G_STATUS] = now;
    return KL_CH_VALUES;
}

/* 'L' 01 i m c hh mm DD MM */
static unsigned on_L(struct kl_model *m, const uint8_t *p, unsigned len, uint64_t now,
                     int *idx)
{
    struct kl_log_entry *e;

    NEED(2);
    if (p[0] != 1) {
        return 0;
    }
    NEED(8);
    if (p[1] >= KL_LOG) {
        return 0;
    }
    e = &m->log[p[1]];
    e->marker = p[2];
    e->code = p[3];
    e->hour = p[4];
    e->minute = p[5];
    e->day = p[6];
    e->month = p[7];
    m->log_seen |= (uint16_t)(1u << p[1]);
    m->seen_us[KL_G_LOG] = now;
    if (idx) {
        *idx = p[1];
    }
    return KL_CH_LOG;
}

/* 'O' 00 i u32 u32 (i < 3 -> alarm_words[2i], [2i+1]; i 3..5 -> one word);
 * 'O' 0A i u32 u32 -> status10[2i], [2i+1] */
static unsigned on_O(struct kl_model *m, const uint8_t *p, unsigned len, uint64_t now)
{
    NEED(6);
    if (p[0] == 0) {
        if (p[1] < 3) {
            NEED(10);
            m->alarm_words[2 * p[1]] = be32(p + 2);
            m->alarm_words[2 * p[1] + 1] = be32(p + 6);
            m->seen_us[KL_G_ALARMS] = now;
            return KL_CH_VALUES | KL_CH_ALARMS;
        }
        if (p[1] < 6) {
            /* the vendor stores these out of bounds (docs §5 'O'); keep them apart */
            m->o_extra[p[1] - 3] = be32(p + 2);
            m->seen_us[KL_G_OEXTRA] = now;
            return KL_CH_VALUES;
        }
        return 0;
    }
    if (p[0] == 0x0A) {
        NEED(10);
        if (p[1] >= 6) {
            return 0;
        }
        m->status10[2 * p[1]] = be32(p + 2);
        m->status10[2 * p[1] + 1] = be32(p + 6);
        m->seen_us[KL_G_STATUS10] = now;
        return KL_CH_VALUES;
    }
    return 0;
}

/* 'S' 0A i u16 u16 (i = 99: no data) / 'S' 0B i 4 x u16 / 'S' 03 x */
/* 'G' 18 r u16: the read-outs of the TFT's "Udlæsninger" pages 3/4 (docs §5 'G') */
static unsigned on_G(struct kl_model *m, const uint8_t *p, unsigned len, uint64_t now)
{
    NEED(4);
    if (p[0] != 0x18 || p[1] >= KL_G18) {
        return 0;
    }
    m->g18[p[1]] = be16(p + 2);
    m->seen_us[KL_G_G18] = now;
    return KL_CH_VALUES;
}

static unsigned on_S(struct kl_model *m, const uint8_t *p, unsigned len, uint64_t now)
{
    NEED(2);
    switch (p[0]) {
    case 0x0A:
        NEED(6);
        if (p[1] >= 8) {
            return 0;
        }
        m->s10a[p[1]] = be16(p + 2);
        m->s10b[p[1]] = be16(p + 4);
        m->seen_us[KL_G_S10] = now;
        return KL_CH_VALUES;
    case 0x0B:
        NEED(10);
        if (p[1] >= 25) {
            return 0;
        }
        for (int k = 0; k < 4; k++) {
            m->service[4 * p[1] + k] = be16(p + 2 + 2 * k);
        }
        m->seen_us[KL_G_SERVICE] = now;
        return KL_CH_VALUES;
    case 0x03:
        m->status_aux2 = p[1];
        m->seen_us[KL_G_STATUS] = now;
        return KL_CH_VALUES;
    default:
        return 0;
    }
}

/* 's' i ...: the start-up bulk read (docs §5 's' table) */
static unsigned on_s(struct kl_model *m, const uint8_t *p, unsigned len, uint64_t now,
                     int *idx)
{
    uint8_t i;

    NEED(1);
    i = p[0];
    p++;
    len--;
    if (i == 0x00) {
        NEED(4);
        memcpy(m->version, p, 4);
        m->seen_us[KL_G_VERSION] = now;
        return KL_CH_VALUES;
    }
    if (i == 0x01) {
        NEED(9);
        memcpy(m->str9, p, 9);
        m->str9[9] = '\0';
        return KL_CH_VALUES;
    }
    if (i == 0x02) {
        NEED(5);
        memcpy(m->str5, p, 5);
        m->str5[5] = '\0';
        return KL_CH_VALUES;
    }
    if (i >= 0x03 && i <= 0x70) {
        NEED(4);
        return setting(m, (uint8_t)(i - 3), p, now, idx);
    }
    if (i >= 0x71 && i <= 0x7A) {
        NEED(2);
        m->temp[i - 0x71] = be16(p);
        m->seen_us[KL_G_TEMP] = now;
        return KL_CH_VALUES;
    }
    if (i >= 0x7B && i <= 0x83) {
        NEED(2);
        m->refrig[i - 0x7B] = be16(p);
        return KL_CH_VALUES;
    }
    if (i == 0x84) {
        m->io_flags = p[0];
        return KL_CH_VALUES;
    }
    if (i == 0x85) {
        NEED(2);
        m->output_mask = be16(p);
        return KL_CH_VALUES;
    }
    if (i == 0x86) {
        NEED(6);
        for (int k = 0; k < 3; k++) {
            m->pwm[k] = be16(p + 2 * k);
        }
        return KL_CH_VALUES;
    }
    if (i >= 0x87 && i <= 0x8C) {
        NEED(4);
        m->alarm_words[i - 0x87] = be32(p);
        m->seen_us[KL_G_ALARMS] = now;
        return KL_CH_VALUES | KL_CH_ALARMS;
    }
    if (i >= 0x8D && i <= 0x98) {
        NEED(4);
        m->status10[i - 0x8D] = be32(p);
        m->seen_us[KL_G_STATUS10] = now;
        return KL_CH_VALUES;
    }
    if (i >= 0x99 && i <= 0xAD) {
        NEED(4);
        m->calendar[i - 0x99] = be32(p);
        m->seen_us[KL_G_CALENDAR] = now;
        return KL_CH_CALENDAR;
    }
    return 0;
}

unsigned kl_model_apply(struct kl_model *m, const struct kl_frame *f, uint64_t now_us,
                        int *idx)
{
    const uint8_t *p = f->p;
    unsigned len = f->len;

    if (idx) {
        *idx = -1;
    }
    if (f->addr == KL_ADDR_BOARD) {
        /* 'X' flag ss mm hh DD MM YY wd: the TFT's clock (docs §5 'X') */
        if (f->cmd == 'X' && len >= 8) {
            m->tft_time = (struct kl_time){ p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7] };
            m->seen_us[KL_G_TFTTIME] = now_us;
        }
        return 0;
    }
    switch (f->cmd) {
    case 'A': return on_A(m, p, len, now_us);
    case 'B': return on_B(m, p, len, now_us);
    case 'C': return on_C(m, p, len, now_us);
    case 'D': return on_D(m, p, len, now_us, idx);
    case 'E': return on_E(m, p, len, now_us);
    case 'G': return on_G(m, p, len, now_us);
    case 'L': return on_L(m, p, len, now_us, idx);
    case 'O': return on_O(m, p, len, now_us);
    case 'S': return on_S(m, p, len, now_us);
    case 's': return on_s(m, p, len, now_us, idx);
    default: return 0;
    }
}
