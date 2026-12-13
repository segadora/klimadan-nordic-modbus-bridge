#include "kl_bus.h"

#include <string.h>

#define CMD_ACK 0x01u
#define SUB_CAL_READ  0x64u /* 'D' 64 n: read calendar day (docs §5 'D') */
#define SUB_CAL_WRITE 0x65u /* 'D' 65 n u32: write calendar day */
#define CAL_NO_DATA   99u   /* 'D' 64 reply index when the board has no data */
#define CAL_HOURS     0x00FFFFFFu

const char *kl_mode_name(enum kl_mode m)
{
    return m == KL_MODE_BRIDGE ? "bridge" : "bypass";
}

const char *kl_job_result_name(enum kl_job_result r)
{
    static const char *const n[] = { "ok", "refused", "mismatch", "timeout", "no_reply",
                                     "invalid" };
    return (unsigned)r < sizeof n / sizeof n[0] ? n[r] : "?";
}

const char *kl_job_type_name(enum kl_job_type t)
{
    static const char *const n[] = { "write", "read", "reset_alarm", "reset_messages", "log",
                                     "read_all", "clear_log", "cal_write", "cal_read",
                                     "g18_read" };
    return (unsigned)t < sizeof n / sizeof n[0] ? n[t] : "?";
}

void kl_bus_init(struct kl_bus *b, struct kl_model *m, const struct kl_bus_io *io, void *ctx)
{
    memset(b, 0, sizeof *b);
    b->m = m;
    b->io = io;
    b->ctx = ctx;
    b->mode = b->want_mode = KL_MODE_BYPASS;
    b->next_id = 1;
    kl_parser_init(&b->ps[0]);
    kl_parser_init(&b->ps[1]);
}

unsigned kl_bus_queued(const struct kl_bus *b)
{
    return b->q_len;
}

int kl_bus_check_write(const struct kl_bus *b, uint8_t idx, uint8_t v)
{
    const struct kl_setting *s;

    if (idx >= KL_SETTINGS) {
        return KL_E_ARG;
    }
    s = &b->m->set[idx];
    if (!s->seen_us) {
        return KL_E_UNKNOWN;
    }
    if (s->type == KL_TYPE_U16 || (idx > 0 && b->m->set[idx - 1].type == KL_TYPE_U16)) {
        return KL_E_U16; /* either byte of a 16-bit setting */
    }
    if (v < s->min || v > s->max) {
        return KL_E_RANGE;
    }
    return 0;
}

static int32_t enqueue(struct kl_bus *b, enum kl_job_type type, uint8_t a, uint8_t v,
                       uint32_t mask)
{
    struct kl_job *j;

    if (b->q_len >= KL_QUEUE) {
        return KL_E_FULL;
    }
    j = &b->q[(b->q_head + b->q_len) % KL_QUEUE];
    memset(j, 0, sizeof *j);
    j->id = b->next_id++;
    if (b->next_id > 0x7FFFFFFFu) {
        b->next_id = 1;
    }
    j->type = (uint8_t)type;
    j->a = a;
    j->v = v;
    j->mask = mask;
    b->q_len++;
    return (int32_t)j->id;
}

bool kl_bus_has_job(const struct kl_bus *b, enum kl_job_type type)
{
    for (unsigned i = 0; i < b->q_len; i++) {
        if (b->q[(b->q_head + i) % KL_QUEUE].type == (uint8_t)type) {
            return true;
        }
    }
    return false;
}

int32_t kl_bus_submit_cal(struct kl_bus *b, uint8_t n, uint32_t mask)
{
    if (n >= KL_CALENDARS || (mask & ~CAL_HOURS)) {
        return KL_E_ARG;
    }
    return enqueue(b, KL_JOB_CAL_WRITE, n, 0, mask);
}

int32_t kl_bus_submit(struct kl_bus *b, enum kl_job_type type, uint8_t a, uint8_t v)
{
    int err;

    switch (type) {
    case KL_JOB_WRITE:
        err = kl_bus_check_write(b, a, v);
        if (err) {
            return err;
        }
        break;
    case KL_JOB_READ:
        if (a >= KL_SETTINGS) {
            return KL_E_ARG;
        }
        break;
    case KL_JOB_RESET_ALARM:
        if (a >= KL_ALARMS_MAX) {
            return KL_E_ARG;
        }
        break;
    case KL_JOB_RESET_MSGS:
    case KL_JOB_LOG:
    case KL_JOB_READ_ALL:
    case KL_JOB_CLEAR_LOG:
    case KL_JOB_CAL_READ:
    case KL_JOB_G18_READ:
        break;
    default:
        return KL_E_ARG; /* KL_JOB_CAL_WRITE goes through kl_bus_submit_cal */
    }
    return enqueue(b, type, a, v, 0);
}

void kl_bus_set_mode(struct kl_bus *b, enum kl_mode mode)
{
    b->want_mode = mode;
    b->mode_pending = mode != b->mode;
}

static void apply_mode(struct kl_bus *b, enum kl_mode mode, const char *why, uint64_t now)
{
    if (mode == b->mode) {
        b->mode_pending = false;
        return;
    }
    if (mode == KL_MODE_BYPASS && b->last_g18_tx_us &&
        now - b->last_g18_tx_us < KL_G18_QUIET_US) {
        /* the board may still answer our last 'G' 18 request up to ~120 ms late;
         * opening the relays earlier would put that reply on the shared wire, the
         * 2026-11-14 corruption (rs485_protocol.md §5 'G'). Wait it out: the tick
         * calls apply_mode again once the quiet time has passed. */
        b->want_mode = mode;
        b->mode_pending = true;
        return;
    }
    b->io->set_bridge_relays(b->ctx, mode == KL_MODE_BRIDGE);
    b->mode = mode;
    b->want_mode = mode;
    b->mode_pending = false;
    b->ack_us = 0;
    b->tft_req_us = 0;
    b->misses = 0;
    b->held_len = 0;
    kl_parser_init(&b->ps[0]);
    kl_parser_init(&b->ps[1]);
    b->io->mode_changed(b->ctx, mode, why);
}

/* ---- jobs ---------------------------------------------------------------- */

static struct kl_job *head(struct kl_bus *b)
{
    return b->q_len ? &b->q[b->q_head] : NULL;
}

static void finish(struct kl_bus *b, enum kl_job_result r, int value)
{
    struct kl_job j = b->q[b->q_head];

    b->q_head = (b->q_head + 1) % KL_QUEUE;
    b->q_len--;
    b->inflight = false;
    b->io->job_done(b->ctx, &j, r, value);
}

static void flush_held(struct kl_bus *b)
{
    if (b->held_len) {
        b->io->send(b->ctx, KL_PORT_BOARD, b->held, b->held_len);
        b->st.forwarded++;
        b->held_len = 0;
    }
}

static void send_job(struct kl_bus *b, uint64_t now)
{
    struct kl_job *j = head(b);
    uint8_t p[6], len = 0, cmd = 0, out[16];
    size_t n;

    if (j->type == KL_JOB_G18_READ &&
        (b->mode != KL_MODE_BRIDGE || b->mode_pending)) {
        /* rs485_protocol.md §5 'G': the board answers our 'G' 18 after 56-96 ms,
         * sometimes ~120 ms after the TFT's next request, and that late reply
         * corrupted the TFT's ACK (2026-11-14). In BYPASS the shared wire would
         * carry it to the TFT: never send it there. In BRIDGE the relays split
         * the bus and replies to our own requests are never forwarded, so the
         * TFT cannot see them. A pending mode switch stops the read at the next
         * step as well: every step would otherwise re-arm the quiet-time gate
         * and hold the relays closed for the rest of the read. */
        finish(b, KL_JR_INVALID, 0);
        return;
    }
    if (j->type == KL_JOB_WRITE && kl_bus_check_write(b, j->a, j->v)) {
        finish(b, KL_JR_INVALID, 0);
        return;
    }
    b->want_idx = -1;
    switch (j->type) {
    case KL_JOB_WRITE:
        cmd = 'D'; p[0] = 2; p[1] = j->a; p[2] = j->v; len = 3; b->want_idx = j->a;
        break;
    case KL_JOB_READ:
        cmd = 'D'; p[0] = 1; p[1] = j->a; len = 2; b->want_idx = j->a;
        break;
    case KL_JOB_RESET_ALARM:
        cmd = 'F'; p[0] = 3; p[1] = j->a; len = 2;
        break;
    case KL_JOB_RESET_MSGS:
        cmd = 'F'; p[0] = 4; len = 1;
        break;
    case KL_JOB_CLEAR_LOG:
        cmd = 'L'; p[0] = 3; p[1] = 0; len = 2;
        break;
    case KL_JOB_READ_ALL:
        cmd = 'D'; p[0] = 1; p[1] = j->step; len = 2; b->want_idx = j->step;
        break;
    case KL_JOB_CAL_WRITE:
        cmd = 'D'; p[1] = j->a; b->want_idx = j->a;
        if (j->step == 0) {
            /* the spec gives no reply layout for 'D' 65: match on cmd and sub only */
            p[0] = SUB_CAL_WRITE; len = 6; b->want_idx = -1;
            p[2] = (uint8_t)(j->mask >> 24); p[3] = (uint8_t)(j->mask >> 16);
            p[4] = (uint8_t)(j->mask >> 8); p[5] = (uint8_t)j->mask; /* big-endian, docs §2 */
        } else {
            p[0] = SUB_CAL_READ; len = 2;
        }
        break;
    case KL_JOB_CAL_READ:
        cmd = 'D'; p[0] = SUB_CAL_READ; p[1] = j->step; len = 2; b->want_idx = j->step;
        break;
    case KL_JOB_G18_READ:
        /* the same request the TFT sends on its read-out pages: 42 47 02 18 r */
        cmd = 'G'; p[0] = 0x18; p[1] = j->step; len = 2; b->want_idx = j->step;
        b->last_g18_tx_us = now; /* KL_G18_QUIET_US starts here */
        b->g18_missed = 0;
        break;
    case KL_JOB_LOG:
        cmd = 'L'; p[0] = 1; p[1] = j->step; len = 2; b->want_idx = j->step;
        if (j->step == 0 && j->tries == 0) {
            b->m->log_seen = 0;
        }
        break;
    default:
        finish(b, KL_JR_INVALID, 0);
        return;
    }
    n = kl_frame_encode(out, sizeof out, KL_ADDR_BOARD, cmd, p, len);
    b->want_cmd = cmd;
    b->want_sub = p[0];
    b->inflight = true;
    b->deadline_us = now + (j->type == KL_JOB_G18_READ ? KL_REPLY_G18_US : KL_REPLY_US);
    b->armed = false;
    b->ack_us = 0;
    b->st.sent++;
    b->io->send(b->ctx, b->mode == KL_MODE_BRIDGE ? KL_PORT_BOARD : KL_PORT_TFT, out, n);
    b->io->frame(b->ctx, KL_SRC_ESP, out, n, true, now);
}

static void job_timeout(struct kl_bus *b)
{
    struct kl_job *j = head(b);

    b->inflight = false;
    if (j->type == KL_JOB_RESET_MSGS) {
        finish(b, KL_JR_NO_REPLY, 0); /* no reply is specified */
        return;
    }
    if (j->type == KL_JOB_CLEAR_LOG && j->tries >= 1) {
        /* 'L' 03: one try; if the frame was lost the log is simply not cleared */
        finish(b, KL_JR_TIMEOUT, 0);
        return;
    }
    b->st.timeouts++;
    if (j->type == KL_JOB_G18_READ) {
        /* no in-cycle retry (owner, 2026-12-10): skip the register for this cycle —
         * the next poll fetches it — instead of hammering it or aborting the rest of
         * the read. The reply may still come late: on_frame counts that. */
        b->g18_missed = (uint8_t)(j->step + 1);
        b->inflight = false;
        j->tries = 0;
        if (++j->step >= KL_G18) {
            finish(b, KL_JR_TIMEOUT, (int)j->step);
        } else if (b->q_len > 1) {
            /* like the reply path: do not hold up a queued write */
            struct kl_job t = *j;
            b->q_head = (b->q_head + 1) % KL_QUEUE;
            b->q[(b->q_head + b->q_len - 1) % KL_QUEUE] = t;
        }
        return;
    }
    if (++j->tries >= KL_TRIES) {
        finish(b, KL_JR_TIMEOUT, 0);
    }
    /* otherwise it stays at the head and goes out in the next window */
}

/* A bottom-board frame while a job is in flight: is it our reply? */
static bool job_reply(struct kl_bus *b, const struct kl_frame *f)
{
    struct kl_job *j = head(b);

    if (!b->inflight || !j || f->cmd != b->want_cmd || f->len < 1 || f->p[0] != b->want_sub) {
        return false;
    }
    if (b->want_idx >= 0 && (f->len < 2 || (f->p[1] != b->want_idx &&
                                            !(b->want_sub == SUB_CAL_READ &&
                                              f->p[1] == CAL_NO_DATA)))) {
        return false;
    }
    b->st.replies++;
    switch (j->type) {
    case KL_JOB_WRITE:
        if (f->len >= 3 && f->p[2] == j->v) {
            finish(b, KL_JR_OK, j->v);
        } else {
            finish(b, KL_JR_MISMATCH, f->len >= 3 ? f->p[2] : -1);
        }
        break;
    case KL_JOB_READ:
        finish(b, KL_JR_OK, f->len >= 3 ? f->p[2] : -1);
        break;
    case KL_JOB_RESET_ALARM:
        /* 'F' 03 01 accepted, 'F' 03 02 refused (docs §5 'F') */
        finish(b, f->len >= 2 && f->p[1] == 1 ? KL_JR_OK : KL_JR_REFUSED,
               f->len >= 2 ? f->p[1] : -1);
        break;
    case KL_JOB_RESET_MSGS:
    case KL_JOB_CLEAR_LOG:
        finish(b, KL_JR_OK, 0);
        break;
    case KL_JOB_LOG:
    case KL_JOB_READ_ALL:
    case KL_JOB_G18_READ: {
        unsigned last = j->type == KL_JOB_LOG ? KL_LOG :
                        j->type == KL_JOB_G18_READ ? KL_G18 : KL_SETTINGS;
        b->inflight = false;
        j->tries = 0;
        if (++j->step >= last) {
            finish(b, KL_JR_OK, (int)last);
        } else if (j->type != KL_JOB_LOG && b->q_len > 1) {
            /* a long read must not hold up a write: go to the back of the queue */
            struct kl_job t = *j;
            b->q_head = (b->q_head + 1) % KL_QUEUE;
            b->q[(b->q_head + b->q_len - 1) % KL_QUEUE] = t;
        }
        break;
    }
    case KL_JOB_CAL_WRITE:
        if (j->step == 0) {
            /* stored; read it back in the next window. The read-back also puts the
             * board's value into the TFT's copy (it stores every 'D' 64 reply), after
             * the vendor TFT's 'D' 65 handler may have overwritten that copy. */
            b->inflight = false;
            j->tries = 0;
            j->step = 1;
        } else if (f->len >= 6 && f->p[1] == j->a) {
            uint32_t got = (uint32_t)f->p[2] << 24 | (uint32_t)f->p[3] << 16 |
                           (uint32_t)f->p[4] << 8 | f->p[5];
            finish(b, got == j->mask ? KL_JR_OK : KL_JR_MISMATCH, (int)got);
        } else {
            finish(b, KL_JR_MISMATCH, -1); /* "no data" or a short reply */
        }
        break;
    case KL_JOB_CAL_READ:
        b->inflight = false;
        j->tries = 0;
        if (++j->step >= KL_CALENDARS) {
            finish(b, KL_JR_OK, (int)KL_CALENDARS);
        } else if (b->q_len > 1) {
            struct kl_job t = *j; /* do not hold up a write */
            b->q_head = (b->q_head + 1) % KL_QUEUE;
            b->q[(b->q_head + b->q_len - 1) % KL_QUEUE] = t;
        }
        break;
    default:
        finish(b, KL_JR_INVALID, 0);
        break;
    }
    return true;
}

/* the display's pushed time vs ours: same calendar date and seconds-of-day
 * closer than 30 s means no rewrite is worth the churn */
static bool x_time_close(const struct kl_time *a, const struct kl_time *b)
{
    if (a->day != b->day || a->month != b->month || a->year != b->year) {
        return false;
    }
    int sa = a->hour * 3600 + a->min * 60 + a->sec;
    int sb = b->hour * 3600 + b->min * 60 + b->sec;
    int d = sa - sb;
    return d < 30 && d > -30;
}

/* the forwarded 'X': replace the time bytes with the bridge's own, re-CRC, and
 * send on the board port. Any decision not to rewrite forwards the original
 * bytes instead. Docs section 'X': the payload is `flag ss mm hh DD MM YY wd`,
 * the weekday Monday=0 (measured). */
static void x_rewrite(struct kl_bus *b, const struct kl_frame *f,
                      const uint8_t *raw, size_t raw_len, uint64_t now)
{
    struct kl_time t;
    uint8_t p[KL_MAX_PAYLOAD];
    uint8_t out[KL_FRAME_MAX];
    int n;

    if (!b->time_fn || !b->time_fn(b->time_ctx, &t)) {
        b->io->send(b->ctx, KL_PORT_BOARD, raw, raw_len);   /* unsynced */
        return;
    }
    if (x_time_close(&t, (const struct kl_time *)f->p)) {
        b->io->send(b->ctx, KL_PORT_BOARD, raw, raw_len);   /* already right */
        return;
    }
    memcpy(p, f->p, f->len);
    p[1] = t.sec;
    p[2] = t.min;
    p[3] = t.hour;
    p[4] = t.day;
    p[5] = t.month;
    p[6] = t.year;
    p[7] = t.weekday;
    n = (int)kl_frame_encode(out, sizeof out, f->addr, f->cmd, p, f->len);
    if (n > 0) {
        b->io->send(b->ctx, KL_PORT_BOARD, out, (size_t)n);
        b->st.time_rewrites++;
        (void)now;
    }
}


/* ---- receive --------------------------------------------------------------- */

static void on_frame(struct kl_bus *b, enum kl_port port, struct kl_parser *ps, bool ok,
                     uint64_t now)
{
    const struct kl_frame *f = &ps->f;
    bool from_tft = b->mode == KL_MODE_BRIDGE ? port == KL_PORT_TFT : f->addr == KL_ADDR_BOARD;
    bool ours = false;

    b->io->frame(b->ctx, from_tft ? KL_SRC_TFT : KL_SRC_BOARD, ps->raw, ps->raw_len, ok, now);
    if (!ok) {
        b->st.bad_crc++;
    } else if (from_tft) {
        b->st.frames_tft++;
        kl_model_apply(b->m, f, now, NULL);
        if (f->cmd == CMD_ACK) {
            /* the quiet window opens, unless the TFT is in the bulk read */
            b->ack_us = b->last_reply_cmd == 's' ? 0 : now;
        } else {
            b->armed = true;
            b->ack_us = 0;
            if (b->inflight && b->mode == KL_MODE_BYPASS) {
                /* the TFT talked over our transaction: the reply is not ours to trust */
                b->st.collisions++;
                job_timeout(b);
            }
        }
    } else {
        unsigned ch;
        int idx;

        b->st.frames_board++;
        b->last_reply_cmd = f->cmd;
        ch = kl_model_apply(b->m, f, now, &idx);
        if (ch) {
            b->io->changed(b->ctx, ch, idx);
        }
        ours = job_reply(b, f);
        if (!ours && f->cmd == 'G' && f->len >= 2 && f->p[0] == 0x18 &&
            b->g18_missed == f->p[1] + 1 &&
            now - b->last_g18_tx_us < KL_G18_SPACING_US) {
            /* the reply to a request we gave up on: late, not lost */
            b->st.late++;
            b->g18_missed = 0;
        }
    }

    if (b->mode != KL_MODE_BRIDGE) {
        return;
    }
    /* store and forward, bad frames included: each side keeps its own CRC handling */
    if (from_tft) {
        if (b->inflight) {
            if (ps->raw_len <= sizeof b->held) {
                memcpy(b->held, ps->raw, ps->raw_len);
                b->held_len = ps->raw_len;
                b->st.held++;
            }
        } else if (f->cmd == 'X' && f->len >= 8 && b->time_fn) {
            /* the display's time push: forward the frame with our time instead
             * of the display's (docs §5 'X'; the board's calendars read this) */
            x_rewrite(b, f, ps->raw, ps->raw_len, now);
            b->st.forwarded++;
        } else {
            b->io->send(b->ctx, KL_PORT_BOARD, ps->raw, ps->raw_len);
            b->st.forwarded++;
        }
        if (ok && f->cmd != CMD_ACK) {
            b->tft_req_us = now;
        }
    } else {
        if (ours) {
            flush_held(b);
            return;
        }
        if (f->cmd == 'G' && f->len >= 2 && f->p[0] == 0x18 &&
            (kl_bus_has_job(b, KL_JOB_G18_READ) ||
             (b->last_g18_tx_us && now - b->last_g18_tx_us < KL_G18_QUIET_US))) {
            /* a late or duplicate reply to our own 'G' 18 read: the board answers
             * up to ~120 ms after the request, past our 100 ms deadline, and a
             * forwarded late reply can collide with the TFT's own frames on U1 —
             * the 2026-11-14 corruption (rs485_protocol.md §5 'G'). The model has
             * the value already (above); the TFT does not get this frame. If a
             * forwarded TFT request is waiting, the board was busy with our read,
             * not dead: hold the fail-safe until the TFT's retry. */
            b->tft_req_us = 0;
            b->misses = 0;
            return;
        }
        b->io->send(b->ctx, KL_PORT_TFT, ps->raw, ps->raw_len);
        b->st.forwarded++;
        b->tft_req_us = 0;
        b->misses = 0;
    }
}

void kl_bus_rx(struct kl_bus *b, enum kl_port port, const uint8_t *d, size_t n, uint64_t now_us)
{
    struct kl_parser *ps;

    if (b->mode == KL_MODE_BYPASS && port != KL_PORT_TFT) {
        return; /* U2 is not connected to anything in bypass */
    }
    ps = &b->ps[port];
    for (size_t i = 0; i < n; i++) {
        uint32_t junk = ps->junk;
        enum kl_pres r = kl_parser_feed(ps, d[i], now_us);

        b->st.junk += ps->junk - junk;
        b->last_rx_us = now_us;
        if (r != KL_P_NONE) {
            on_frame(b, port, ps, r == KL_P_FRAME, now_us);
        }
    }
}

static bool bus_quiet(const struct kl_bus *b, uint64_t now)
{
    return !kl_parser_busy(&b->ps[0]) && !kl_parser_busy(&b->ps[1]) &&
           now - b->last_rx_us >= KL_INJECT_DELAY_US;
}

void kl_bus_set_time_source(struct kl_bus *b, kl_time_fn fn, void *ctx)
{
    b->time_fn = fn;
    b->time_ctx = ctx;
}

void kl_bus_tick(struct kl_bus *b, uint64_t now)
{
    bool window;

    if (b->inflight && now >= b->deadline_us) {
        job_timeout(b);
        flush_held(b);
    }

    if (b->mode == KL_MODE_BRIDGE && b->tft_req_us && now - b->tft_req_us > KL_FAILSAFE_US) {
        b->tft_req_us = 0;
        if (++b->misses >= KL_FAILSAFE_MISSES) {
            b->st.failsafe++;
            b->inflight = false;
            apply_mode(b, KL_MODE_BYPASS, "fail-safe: the bottom board stopped answering", now);
            return;
        }
    }

    if (b->ack_us && now - b->ack_us > KL_INJECT_WINDOW_US) {
        b->ack_us = 0; /* too late in this cycle */
    }
    window = b->ack_us && now - b->ack_us >= KL_INJECT_DELAY_US && bus_quiet(b, now) &&
             !b->inflight && !b->held_len;

    if (b->mode_pending) {
        if ((window || (!b->inflight && b->last_rx_us + KL_MODE_IDLE_US <= now))) {
            apply_mode(b, b->want_mode, "requested", now);
        }
        return; /* no jobs while a mode change is waiting */
    }
    if (window && b->armed && b->q_len &&
        !(head(b)->type == KL_JOB_G18_READ && b->last_g18_tx_us &&
          now - b->last_g18_tx_us < KL_G18_SPACING_US)) {
        send_job(b, now);
    }
}
