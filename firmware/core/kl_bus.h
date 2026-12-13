/* The bridge on the display bus: listening, forwarding and its own requests.
 *
 * Two modes, matching the bypass relays K1/K2 (hardware/bridge/DESIGN.md §1):
 *
 *   BYPASS  relays off (power-up state). TFT and bottom board share one bus; U1
 *           (port TFT) hears both directions. The bridge is a second master.
 *   BRIDGE  relays on. The TFT segment is on U1, the bottom board on U2. Every frame
 *           is stored and forwarded to the other side; replies to the bridge's own
 *           requests are not forwarded while it waits for them, and late or duplicate
 *           ones are held back altogether (KL_G18_QUIET_US): the board answers 'G' 18
 *           up to ~120 ms late, and a forwarded late reply can collide with the
 *           TFT's own frames (rs485_protocol.md §5 'G', 2026-11-14).
 *
 * The bridge's own requests (jobs) follow the rule in klimadan-firmware
 * docs/rs485_protocol.md §6.4: the bottom board does not answer the TFT's ACK, so after
 * each ACK the bus is quiet for ~100 ms. The bridge waits for the ACK, waits 2 ms with
 * the bus silent, then sends exactly one frame and waits for its reply. It sends at
 * most one frame per TFT poll cycle (a new TFT request must be seen in between), so
 * the TFT's own polling is never starved. Never inside the start-up bulk read ('s'),
 * where the TFT sends the next request right after its ACK (docs §3 "fast path").
 *
 * Setting writes are checked against the min/max the bottom board last reported for
 * that setting ('D' 01/02/03 or 's' replies) when queued and again when sent; 16-bit
 * settings (type 0x15) are refused, since docs/ does not say how min/max apply.
 *
 * 'G' 18 jobs (KL_JOB_G18_READ) only run in BRIDGE mode: in BYPASS the shared wire
 * would carry the board's late reply between the TFT's frames, where it corrupted the
 * TFT's ACK (rs485_protocol.md §5 'G', 2026-11-14). In bypass such a job finishes
 * KL_JR_INVALID at send time, without transmitting.
 *
 * Fail-safe: in BRIDGE mode, if 5 forwarded TFT requests in a row get no reply from the
 * bottom board within 100 ms, the bus drops back to BYPASS at once.
 *
 * Hardware-independent. Time is the caller's monotonic microsecond clock. */
#ifndef KL_BUS_H
#define KL_BUS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "kl_frame.h"
#include "kl_model.h"

#define KL_INJECT_DELAY_US   2000u   /* after the ACK, with the bus silent (docs §6.4) */
#define KL_INJECT_WINDOW_US  30000u  /* do not start later than this after the ACK */
/* Reply turnaround for our own frames. The board answers the TFT after ~10 ms (max 30)
 * but our frames, sent 2 ms after the ACK, after 38-45 ms (rs485_protocol.md §6 item 7,
 * measured 2026-11-13). The reply still comes long before the TFT's next request
 * (~110 ms after the ACK). */
#define KL_REPLY_US          80000u
/* 'G' 18 replies take longer (the board presumably fetches them from the SEC board
 * first): in bridge mode on the PCB, 2026-12-10, median 135 ms and up to 196 ms, and
 * about a quarter of the requests got no reply. The TFT's next request comes ~106 ms
 * after ours and is held until our reply or this deadline, and the TFT gives up after
 * 100 ms: so the deadline stays at 150 ms rather than covering the slowest reply
 * (measured then: held requests answered after 48 ms, 89 ms at worst). */
#define KL_REPLY_G18_US      150000u
#define KL_TRIES             3u
/* No in-cycle retry of 'G' 18 (owner, 2026-12-10): a step that does not answer is
 * skipped for the cycle and fetched by the next poll, so a silent board costs one
 * window per register and cannot abort the read of the other registers.
 *
 * Two 'G' 18 requests are at least this far apart: the board drops a request that
 * arrives while it still works on the previous one (after a late reply the next
 * request was lost 19 of 27 times, after a reply in time 3 of 39). A late reply is
 * still decoded into the model. */
#define KL_G18_SPACING_US    250000u
/* After our own 'G' 18 traffic: hold the board's 'G' 18 replies back from the TFT
 * segment, and keep the bypass relays open (bridge mode) this long — replies come
 * up to ~196 ms after the request, past our deadline. */
#define KL_G18_QUIET_US      200000u
#define KL_QUEUE             16u
#define KL_FAILSAFE_US       100000u /* TFT's own reply timeout (docs §3) */
#define KL_FAILSAFE_MISSES   5u
#define KL_MODE_IDLE_US      2000000u/* switch relays without an ACK after 2 s of silence */

enum kl_mode { KL_MODE_BYPASS, KL_MODE_BRIDGE };
enum kl_port { KL_PORT_TFT, KL_PORT_BOARD }; /* U1, U2 */
enum kl_src { KL_SRC_TFT, KL_SRC_BOARD, KL_SRC_ESP };

enum kl_job_type {
    KL_JOB_WRITE,       /* 'D' 02 i v: write one setting */
    KL_JOB_READ,        /* 'D' 01 i: read one setting (value, min, max, type) */
    KL_JOB_RESET_ALARM, /* 'F' 03 n: reset active alarm n */
    KL_JOB_RESET_MSGS,  /* 'F' 04: reset alarm messages (reply not specified) */
    KL_JOB_LOG,         /* 'L' 01 0..9: read the alarm log */
    KL_JOB_READ_ALL,    /* 'D' 01 0..109: re-read every setting (one per window) */
    KL_JOB_CLEAR_LOG,   /* 'L' 03 00: clear the alarm log */
    KL_JOB_CAL_WRITE,   /* 'D' 65 n u32, then 'D' 64 n to read it back (one day) */
    KL_JOB_CAL_READ,    /* 'D' 64 0..20: re-read all three calendars */
    KL_JOB_G18_READ,    /* 'G' 18 0..18: the read-outs (EXV, superheat, currents, ...) */
};

enum kl_job_result {
    KL_JR_OK,
    KL_JR_REFUSED,  /* 'F' 03 02: the board refuses (within ~2 min of the alarm) */
    KL_JR_MISMATCH, /* 'D' 02 echo holds another value than written; value = echo */
    KL_JR_TIMEOUT,  /* no reply after KL_TRIES attempts */
    KL_JR_NO_REPLY, /* sent once, the spec defines no reply to wait for */
    KL_JR_INVALID,  /* the check at send time failed (limits changed) */
};

enum kl_err {
    KL_E_FULL = -1,    /* queue full */
    KL_E_ARG = -2,     /* index out of range */
    KL_E_UNKNOWN = -3, /* setting limits not received yet */
    KL_E_U16 = -4,     /* 16-bit setting */
    KL_E_RANGE = -5,   /* value outside [min, max] */
};

struct kl_job {
    uint32_t id;
    uint8_t type;
    uint8_t a;     /* setting index / alarm number */
    uint8_t v;     /* value to write */
    uint8_t step;  /* KL_JOB_LOG: entry index */
    uint8_t tries;
    uint32_t mask;  /* KL_JOB_CAL_WRITE: hours 0..23 of calendar day a */
};

struct kl_bus_io {
    void (*send)(void *ctx, enum kl_port port, const uint8_t *d, size_t n);
    void (*set_bridge_relays)(void *ctx, bool on);
    /* Every frame seen or sent, for the bus log. */
    void (*frame)(void *ctx, enum kl_src src, const uint8_t *raw, size_t n, bool crc_ok,
                  uint64_t now_us);
    void (*job_done)(void *ctx, const struct kl_job *job, enum kl_job_result r, int value);
    /* The model changed (KL_CH_* bits, idx as in kl_model_apply). */
    void (*changed)(void *ctx, unsigned ch, int idx);
    void (*mode_changed)(void *ctx, enum kl_mode mode, const char *why);
};

struct kl_bus_stats {
    uint32_t frames_tft, frames_board, bad_crc, junk;
    uint32_t sent, replies, timeouts, collisions;
    uint32_t late;          /* 'G' 18 timeouts whose reply still arrived (and was used) */
    uint32_t forwarded, held, failsafe;
    uint32_t time_rewrites; /* 'X' payloads replaced with the bridge's own time */
};

/* time source for the bus: when set, forwarded 'X' frames (the display's time
 * push, docs §5 'X') get their time bytes rewritten with this source's local
 * time, so the board's calendars run on the bridge's clock instead of the
 * display's RTC. Return false = not synced: the frame passes through
 * untouched. NULL source = never rewrite (the default). */
struct kl_time;
typedef bool (*kl_time_fn)(void *ctx, struct kl_time *out);

struct kl_bus {
    struct kl_model *m;
    const struct kl_bus_io *io;
    void *ctx;

    enum kl_mode mode, want_mode;
    bool mode_pending;
    struct kl_parser ps[2];

    uint64_t last_rx_us;   /* last byte on any port */
    uint64_t ack_us;       /* TFT ACK that opened the current quiet window; 0 = none */
    bool armed;            /* a TFT request was seen since our last frame */
    uint8_t last_reply_cmd;/* cmd of the last bottom-board frame */

    struct kl_job q[KL_QUEUE];
    unsigned q_head, q_len;
    uint32_t next_id;

    bool inflight;
    uint8_t want_cmd, want_sub;
    int want_idx;          /* -1 = any */
    uint64_t deadline_us;

    /* BRIDGE mode */
    uint8_t held[KL_FRAME_MAX]; /* a TFT frame that arrived while we waited for a reply */
    uint16_t held_len;
    uint64_t tft_req_us;   /* forwarded TFT request awaiting the board's reply; 0 = none */
    unsigned misses;
    uint8_t g18_missed;      /* register + 1 of a timed-out 'G' 18 request; 0 = none */
    uint64_t last_g18_tx_us; /* our last own 'G' 18 request; 0 = none (KL_G18_QUIET_US) */

    struct kl_bus_stats st;
    kl_time_fn time_fn;    /* NULL: forward 'X' frames untouched */
    void *time_ctx;
};

void kl_bus_init(struct kl_bus *b, struct kl_model *m, const struct kl_bus_io *io, void *ctx);
void kl_bus_rx(struct kl_bus *b, enum kl_port port, const uint8_t *d, size_t n, uint64_t now_us);
/* Call at least every millisecond. */
void kl_bus_tick(struct kl_bus *b, uint64_t now_us);

/* Queue a job; returns its id (> 0) or a kl_err. */
int32_t kl_bus_submit(struct kl_bus *b, enum kl_job_type type, uint8_t a, uint8_t v);
/* Queue a calendar day write: n = (calendar - 1) * 7 + day (0..20), mask = hours
 * 0..23. The job reads the day back and reports ok or mismatch (value = what the
 * board holds). Returns the job id or KL_E_ARG / KL_E_FULL. */
int32_t kl_bus_submit_cal(struct kl_bus *b, uint8_t n, uint32_t mask);
/* True if a job of this type is queued or running. */
bool kl_bus_has_job(const struct kl_bus *b, enum kl_job_type type);
/* Check a setting write without queueing it (same rules as submit). */
int kl_bus_check_write(const struct kl_bus *b, uint8_t idx, uint8_t v);
/* Switch mode; the relays move in the next quiet window. */
void kl_bus_set_mode(struct kl_bus *b, enum kl_mode mode);
void kl_bus_set_time_source(struct kl_bus *b, kl_time_fn fn, void *ctx);
unsigned kl_bus_queued(const struct kl_bus *b);

const char *kl_mode_name(enum kl_mode m);
const char *kl_job_result_name(enum kl_job_result r);
const char *kl_job_type_name(enum kl_job_type t);

#endif
