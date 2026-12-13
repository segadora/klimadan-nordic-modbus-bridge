/* What the bridge knows about the heat pump, decoded from frames seen on the bus.
 *
 * Source of truth: klimadan-firmware docs/rs485_protocol.md §5 (frame layouts),
 * docs/analysis/variables.csv and cloud.md (meaning and scaling). Values are kept
 * raw, as on the wire; kl_json.c scales them.
 *
 * Every reply of the bottom board names its own sub-command and index, so a reply
 * can be decoded without knowing the request: that is what lets the bridge listen
 * passively while the TFT is the master. Not decoded, because docs/ does not
 * specify the layout (klimadan-firmware AGENTS.md R12): 'A' 02/05, 'L' 02, 'L' 0A,
 * the 'G' service replies other than 'G' 18 (read-outs, docs §5 'G'), and the 'D' 65
 * reply. */
#ifndef KL_MODEL_H
#define KL_MODEL_H

#include <stdbool.h>
#include <stdint.h>

#include "kl_frame.h"

#define KL_SETTINGS   110u
#define KL_TYPE_U16   0x15u /* the setting spans value[i] (high) and value[i+1] (low) */
#define KL_CALENDARS  21u   /* 3 calendars x 7 days */
#define KL_LOG        10u
#define KL_G18        19u   /* 'G' 18 r read-outs, r = 0..18 (docs §5 'G') */

/* Groups of values, each with the time it was last received (0 = never). */
enum kl_group {
    KL_G_TEMP,      /* 'A' 01 00/01: temp[0..8] */
    KL_G_REFRIG,    /* 'A' 01 02: refrig[0..4], temp[9] */
    KL_G_PERF,      /* 'A' 01 03: COP, SCOP, heat output */
    KL_G_A0104,     /* 'A' 01 04 */
    KL_G_OUTBITS,   /* 'A' 04 */
    KL_G_STATUS,    /* 'E' 01/02 */
    KL_G_IOFLAGS,   /* 'B' 01 00 */
    KL_G_OUTMASK,   /* 'B' 01 01 */
    KL_G_PWM,       /* 'B' 01 02 */
    KL_G_COUNTERS,  /* 'C' 00 */
    KL_G_C10,       /* 'C' 0A */
    KL_G_ALARMS,    /* 'O' 00 0..2: alarm_words */
    KL_G_OEXTRA,    /* 'O' 00 3..5 */
    KL_G_STATUS10,  /* 'O' 0A */
    KL_G_S10,       /* 'S' 0A */
    KL_G_SERVICE,   /* 'S' 0B */
    KL_G_CALENDAR,  /* 'D' 64 */
    KL_G_LOG,       /* 'L' 01 */
    KL_G_VERSION,   /* 's' 00..02 */
    KL_G_TFTTIME,   /* the TFT's 'X' request */
    KL_G_G18,       /* 'G' 18: g18[0..18] */
    KL_G_COUNT
};

struct kl_setting {
    uint8_t v, min, max, type;
    uint64_t seen_us; /* when value + limits were last received; 0 = never */
};

struct kl_log_entry {
    uint8_t marker, code, hour, minute, day, month;
};

struct kl_time {
    uint8_t flag, sec, min, hour, day, month, year, weekday;
};

struct kl_model {
    uint16_t temp[10];      /* x0.1 degC, bit 15 = negative: -(0xFFFF - raw) */
    uint16_t refrig[17];    /* [0..2] x0.01 degC (same sign rule), [3,4] bar x0.01,
                               [5] COP x1000, [6] SCOP x1000, [7] heat output W */
    uint8_t output_bits;    /* 'A' 04: bit n ok / bit n+4 fail */
    uint8_t op_status;      /* 0..9, see kl_status_name() */
    uint8_t status_aux1, status_aux2;
    uint8_t io_flags;
    uint16_t output_mask;   /* relay/output bits (I) */
    uint16_t pwm[4];        /* 12-bit outputs */
    uint32_t counters[20];  /* [0..9] run time in s */
    uint16_t c10[20];
    struct kl_setting set[KL_SETTINGS];
    uint32_t calendar[KL_CALENDARS]; /* bits 0..23 = hours */
    uint32_t alarm_words[6];/* [2..5] = active alarm bitmap: alarm n = bit 16 + n from [2] */
    uint32_t o_extra[3];
    uint32_t status10[12];  /* [0] tap water x0.1, [1] desired flow x0.1, [2] demand */
    uint16_t s10a[8], s10b[8];
    uint16_t g18[KL_G18];   /* 'G' 18 read-outs (EXV, superheat, currents, inverter) */
    uint16_t service[100];
    struct kl_log_entry log[KL_LOG];
    uint16_t log_seen;      /* bit i = log slot i received since the last fetch start */
    uint8_t version[4];
    char str9[10], str5[6];
    struct kl_time tft_time;
    uint64_t seen_us[KL_G_COUNT];
};

/* What a frame changed, for callers that react to it. */
enum {
    KL_CH_VALUES   = 1u << 0,
    KL_CH_SETTING  = 1u << 1, /* *idx = setting index */
    KL_CH_ALARMS   = 1u << 2,
    KL_CH_LOG      = 1u << 3, /* *idx = log slot */
    KL_CH_CALENDAR = 1u << 4,
};

void kl_model_init(struct kl_model *m);
/* Apply a frame seen on the bus at now_us (> 0). Frames from the bottom board update
 * the model; of the TFT's requests only 'X' (its clock) is used. Returns KL_CH_* bits;
 * *idx (may be NULL) gets the setting index or log slot. */
unsigned kl_model_apply(struct kl_model *m, const struct kl_frame *f, uint64_t now_us,
                        int *idx);

/* bit 15 set = negative with magnitude 0xFFFF - raw (docs §2) */
static inline int kl_signed15(uint16_t raw)
{
    return (raw & 0x8000u) ? -(int)(0xFFFFu - raw) : (int)raw;
}

/* Behov (demand), status10[2]: cloud.md §1.3 d9 tests bit 27; negative values are
 * one's complement. Result in the same unit as the raw value (tenths). */
static inline long kl_demand(uint32_t raw)
{
    return (raw & (1ul << 27)) ? -(long)(~raw) : (long)raw;
}

const char *kl_status_name(uint8_t s);

/* True when alarm n (code 0x50 + n) is active. */
bool kl_alarm_active(const struct kl_model *m, unsigned n);
#define KL_ALARMS_MAX 112u /* words 2..5 = 128 bits, alarm 0 is bit 16 of word 2 */

#endif
