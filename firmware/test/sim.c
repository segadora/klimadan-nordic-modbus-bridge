#include "sim.h"

#include <stdio.h>
#include <string.h>

enum { P_TFT, P_BOARD, P_U1, P_U2, P_COUNT };
enum { T_IDLE, T_WAIT_REPLY, T_WAIT_ACKTO };

/* ---- wire ------------------------------------------------------------------ */

static int seg_of(const struct sim *s, int party)
{
    if (!s->bridge_relays) {
        return party == P_U2 ? 2 : 0; /* U2 hangs on the open NO contacts */
    }
    return (party == P_TFT || party == P_U1) ? 0 : 1;
}

static uint64_t busy_until(const struct sim *s, int sender)
{
    uint64_t t = 0;

    for (unsigned i = 0; i < SIM_MAX_TX; i++) {
        const struct sim_tx *x = &s->tx[i];
        if (x->used && x->sender == sender) {
            uint64_t end = x->start + (uint64_t)x->n * SIM_BYTE_US;
            if (end > t) {
                t = end;
            }
        }
    }
    return t;
}

static void transmit(struct sim *s, int sender, const uint8_t *d, size_t n)
{
    struct sim_tx *x = NULL;
    uint64_t start = busy_until(s, sender);
    uint64_t end;

    if (start < s->now) {
        start = s->now;
    }
    end = start + (uint64_t)n * SIM_BYTE_US;
    for (unsigned i = 0; i < SIM_MAX_TX; i++) {
        if (!s->tx[i].used) {
            x = &s->tx[i];
            break;
        }
    }
    if (!x || n > KL_FRAME_MAX) {
        fprintf(stderr, "sim: tx table full\n");
        return;
    }
    memset(x, 0, sizeof *x);
    x->used = true;
    x->sender = sender;
    x->seg = seg_of(s, sender);
    x->start = start;
    x->n = (uint16_t)n;
    memcpy(x->d, d, n);
    /* two drivers on one wire at the same time */
    for (unsigned i = 0; i < SIM_MAX_TX; i++) {
        struct sim_tx *o = &s->tx[i];
        uint64_t oend = o->start + (uint64_t)o->n * SIM_BYTE_US;
        if (o != x && o->used && o->seg == x->seg && o->sender != sender &&
            o->start < end && start < oend) {
            o->corrupt = x->corrupt = true;
            s->collisions++;
        }
    }
}

static void send_frame(struct sim *s, int sender, uint8_t addr, uint8_t cmd, const uint8_t *p,
                       uint8_t len)
{
    uint8_t out[KL_FRAME_MAX];
    size_t n = kl_frame_encode(out, sizeof out, addr, cmd, p, len);

    transmit(s, sender, out, n);
}

/* ---- TFT --------------------------------------------------------------------- */

static void tft_request(struct sim *s, uint8_t cmd, const uint8_t *p, uint8_t len)
{
    send_frame(s, P_TFT, KL_ADDR_BOARD, cmd, p, len);
    s->tft.requests++;
    s->tft.state = T_WAIT_REPLY;
    s->tft.deadline = s->now + SIM_TFT_TO_US;
}

static void tft_poll(struct sim *s)
{
    struct sim_tft *t = &s->tft;
    uint8_t p[8] = { 0 };

    if (t->bulk) {
        p[0] = t->bulk_idx;
        tft_request(s, 's', p, 1);
        return;
    }
    switch (t->rr) {
    case 1: p[0] = 1; p[1] = 5; p[2] = 4; p[3] = 3; p[4] = 9; p[5] = 11; p[6] = 26; p[7] = 1;
        tft_request(s, 'X', p, 8); break;
    case 3: p[0] = 1; tft_request(s, 'E', p, 1); break;
    case 5: p[0] = 1; p[1] = t->a_page; tft_request(s, 'A', p, 2); break;
    case 7:
        p[0] = 1; p[1] = t->b_page;
        if (t->b_page == 1) {
            p[2] = 0x12; p[3] = 0x34;
            tft_request(s, 'B', p, 4);
        } else {
            tft_request(s, 'B', p, 2);
        }
        break;
    case 9: p[0] = 1; p[1] = t->d_idx; tft_request(s, 'D', p, 2); break;
    case 11: p[0] = 0; p[1] = t->o_idx; tft_request(s, 'O', p, 2); break;
    case 12: p[0] = 0x0A; p[1] = t->c10_idx; tft_request(s, 'C', p, 2); break;
    case 13: p[0] = 0x0A; p[1] = t->o10_idx; tft_request(s, 'O', p, 2); break;
    default: p[0] = 0; p[1] = t->c_idx; tft_request(s, 'C', p, 2); break; /* 2,4,6,8,10 */
    }
    t->rr = (uint8_t)(t->rr % 13u + 1u);
}

static void tft_on_reply(struct sim *s, const struct kl_frame *f)
{
    struct sim_tft *t = &s->tft;
    static const uint8_t ack = 0x38;
    const uint8_t *p = f->p;

    t->replies++;
    if (t->state != T_WAIT_REPLY) {
        t->foreign++;
    }
    send_frame(s, P_TFT, KL_ADDR_BOARD, 0x01, &ack, 1); /* ACK every valid reply */
    t->state = T_WAIT_ACKTO;
    t->deadline = s->now + SIM_TFT_TO_US;
    t->last_reply_cmd = f->cmd;

    if (f->len >= 2) {
        switch (f->cmd) {
        case 'C':
            if (p[0] == 0 && p[1] < 20) t->c_idx = (uint8_t)((p[1] + 1) % 20);
            if (p[0] == 0x0A && p[1] < 20) t->c10_idx = (uint8_t)((p[1] + 1) % 20);
            break;
        case 'A': if (p[0] == 1) t->a_page = (uint8_t)((p[1] + 1) % 5); break;
        case 'B': if (p[0] == 1) t->b_page = (uint8_t)((p[1] + 1) % 3); break;
        case 'D':
            if (p[0] == 0x64 && p[1] < KL_CALENDARS && f->len >= 6) {
                t->cal[p[1]] = (uint32_t)p[2] << 24 | (uint32_t)p[3] << 16 |
                               (uint32_t)p[4] << 8 | p[5];
            }
            if (p[0] == 0x65) {
                t->cal65++;
                if (t->cal_wday < 7) {
                    t->cal[(t->cal_wcal - 1) * 7 + t->cal_wday] = t->cal_buf[t->cal_wday];
                }
                t->cal_wday++;
            }
            if ((p[0] == 1 || p[0] == 2) && p[1] < KL_SETTINGS && f->len >= 3) {
                t->set_v[p[1]] = p[2];
            }
            if (p[0] == 1) t->d_idx = (uint8_t)((p[1] + 1) % KL_SETTINGS);
            break;
        case 'O':
            if (p[0] == 0) t->o_idx = (uint8_t)((p[1] + 1) % 6);
            if (p[0] == 0x0A) t->o10_idx = (uint8_t)((p[1] + 1) % 6);
            break;
        default: break;
        }
    }
    if (f->cmd == 's' && t->bulk) {
        if (++t->bulk_idx > 0xAD) {
            t->bulk = false;
        }
        t->state = T_IDLE; /* fast path: the next request follows at once */
    }
}

static void tft_tick(struct sim *s)
{
    struct sim_tft *t = &s->tft;

    if (t->state != T_IDLE && s->now >= t->deadline) {
        if (t->state == T_WAIT_REPLY) {
            t->timeouts++;
        }
        t->state = T_IDLE;
    }
    if (t->state == T_IDLE) {
        tft_poll(s);
    }
}

/* ---- bottom board ------------------------------------------------------------ */

static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}

static void reply(struct sim *s, uint8_t cmd, const uint8_t *p, uint8_t len)
{
    /* a request that is one of the bridge's own frames (it is still on the wire or
     * just ended) gets the slow answer seen on the real board */
    bool esp = s->esp_sent_at && s->now - s->esp_sent_at < 5000u;

    s->board_reply_n = (uint16_t)kl_frame_encode(s->board_reply, sizeof s->board_reply,
                                                 KL_ADDR_TFT, cmd, p, len);
    s->board_reply_at = s->now + (esp ? SIM_ESP_REPLY_US : SIM_REPLY_US);
}

static void board_setting(const struct sim_board *b, uint8_t *r, uint8_t i)
{
    r[0] = b->set[i].v; r[1] = b->set[i].min; r[2] = b->set[i].max; r[3] = b->set[i].type;
}

static void board_bulk(struct sim *s, uint8_t i)
{
    struct sim_board *b = &s->board;
    uint8_t r[16] = { i };
    uint8_t n = 1;

    if (i == 0) { r[1] = 1; r[2] = 2; r[3] = 3; r[4] = 4; n = 5; }
    else if (i == 1) { memcpy(r + 1, "SERIAL123", 9); n = 10; }
    else if (i == 2) { memcpy(r + 1, "ABCDE", 5); n = 6; }
    else if (i <= 0x70) { board_setting(b, r + 1, (uint8_t)(i - 3)); n = 5; }
    else if (i <= 0x7A) { put16(r + 1, b->temp[i - 0x71]); n = 3; }
    else if (i <= 0x83) { put16(r + 1, b->refrig[i - 0x7B]); n = 3; }
    else if (i == 0x84) { r[1] = 7; n = 2; }
    else if (i == 0x85) { put16(r + 1, 0x0101); n = 3; }
    else if (i == 0x86) { n = 7; }
    else if (i <= 0x8C) { put32(r + 1, b->alarm_words[i - 0x87]); n = 5; }
    else if (i <= 0x98) { put32(r + 1, b->status10[i - 0x8D]); n = 5; }
    else { put32(r + 1, b->calendar[i - 0x99]); n = 5; }
    reply(s, 's', r, n);
}

static void board_on_request(struct sim *s, const struct kl_frame *f)
{
    struct sim_board *b = &s->board;
    const uint8_t *p = f->p;
    uint8_t r[16] = { 0 };

    if (f->cmd == 0x01) {
        return; /* the ACK is never answered (docs §6.1) */
    }
    b->requests++;
    if (b->mute) {
        return;
    }
    switch (f->cmd) {
    case 'X':
        b->last_x_len = (uint8_t)(f->len < sizeof b->last_x ? f->len : sizeof b->last_x);
        memcpy(b->last_x, p, b->last_x_len);
        r[0] = 1; reply(s, 'X', r, 1); break;
    case 'E': r[0] = 1; r[1] = b->op_status; r[2] = 0; r[3] = 0; reply(s, 'E', r, 4); break;
    case 's': board_bulk(s, p[0]); break;
    case 'C':
        r[0] = p[0]; r[1] = p[1];
        if (p[0] == 0) { put32(r + 2, b->counters[p[1] % 20]); reply(s, 'C', r, 6); }
        else { put16(r + 2, (uint16_t)(1000 + p[1])); reply(s, 'C', r, 4); }
        break;
    case 'A': {
        static const uint8_t n_words[5] = { 5, 4, 6, 6, 6 };
        uint8_t pg = p[1] % 5;
        r[0] = 1; r[1] = pg;
        for (int k = 0; k < n_words[pg]; k++) {
            uint16_t v = pg == 0 ? b->temp[k] : pg == 1 ? b->temp[5 + k]
                       : pg == 2 ? (k < 5 ? b->refrig[k] : b->temp[9])
                       : pg == 3 ? b->refrig[(int[]){ 5, 6, 7, 8, 10, 11 }[k]] : 0;
            put16(r + 2 + 2 * k, v);
        }
        reply(s, 'A', r, (uint8_t)(2 + 2 * n_words[pg]));
        break;
    }
    case 'B':
        r[0] = 1; r[1] = p[1];
        if (p[1] == 0) { r[2] = 7; reply(s, 'B', r, 3); }
        else if (p[1] == 1) { put16(r + 2, 0x0103); reply(s, 'B', r, 4); }
        else { put16(r + 2, 4095); put16(r + 4, 2048); reply(s, 'B', r, 10); }
        break;
    case 'D': {
        uint8_t i = p[1];
        if (p[0] == 0x64) {
            r[0] = 0x64;
            if (i >= KL_CALENDARS || b->cal_no_data) {
                r[1] = 99;
            } else {
                r[1] = i;
                put32(r + 2, b->calendar[i]);
            }
            reply(s, 'D', r, 6);
            break;
        }
        if (p[0] == 0x65) {
            /* the reply layout is not in the spec; the bridge does not depend on it */
            if (i < KL_CALENDARS && f->len >= 6) {
                b->calendar[i] = (uint32_t)p[2] << 24 | (uint32_t)p[3] << 16 |
                                 (uint32_t)p[4] << 8 | p[5];
                b->cal_writes++;
            }
            r[0] = 0x65; r[1] = i;
            reply(s, 'D', r, 2);
            break;
        }
        if (i >= KL_SETTINGS) break;
        if (p[0] == 2 && f->len >= 3) {
            b->writes++;
            if (p[2] >= b->set[i].min && p[2] <= b->set[i].max) {
                b->set[i].v = p[2];
            }
        }
        r[0] = p[0]; r[1] = i;
        board_setting(b, r + 2, i);
        reply(s, 'D', r, 6);
        break;
    }
    case 'O':
        r[0] = p[0]; r[1] = p[1];
        if (p[0] == 0 && p[1] < 3) {
            put32(r + 2, b->alarm_words[2 * p[1]]); put32(r + 6, b->alarm_words[2 * p[1] + 1]);
        } else if (p[0] == 0x0A && p[1] < 6) {
            put32(r + 2, b->status10[2 * p[1]]); put32(r + 6, b->status10[2 * p[1] + 1]);
        }
        reply(s, 'O', r, 10);
        break;
    case 'G':
        if (p[0] == 0x18 && f->len >= 2 && p[1] < KL_G18 &&
            !(b->g18_busy && s->now % 2000000u < 400000u)) {
            if (b->g18_latency_us && s->g18_reply_n) {
                b->g18_dropped++;
                break;
            }
            r[0] = 0x18; r[1] = p[1];
            put16(r + 2, b->g18[p[1]]);
            b->g18_requests++;
            if (b->g18_latency_us) {
                s->g18_reply_n = (uint16_t)kl_frame_encode(s->g18_reply, sizeof s->g18_reply,
                                                           KL_ADDR_TFT, 'G', r, 4);
                s->g18_reply_at = s->now + b->g18_latency_us;
            } else if (b->g18_late_every && b->g18_requests % b->g18_late_every == 0) {
                /* late, in its own slot: newer requests do not cancel it */
                s->g18_reply_n = (uint16_t)kl_frame_encode(s->g18_reply, sizeof s->g18_reply,
                                                           KL_ADDR_TFT, 'G', r, 4);
                s->g18_reply_at = s->now + SIM_G18_LATE_US;
            } else {
                reply(s, 'G', r, 4);
                s->board_reply_at = s->now + SIM_G18_REPLY_US;
            }
        }
        break;
    case 'F':
        if (p[0] == 3 && f->len >= 2) {
            unsigned g = p[1] + 16u;
            uint32_t *w = &b->alarm_words[2 + g / 32u];
            r[0] = 3;
            r[1] = (*w >> (g % 32u)) & 1u ? 1 : 2;
            *w &= ~(1u << (g % 32u));
            reply(s, 'F', r, 2);
        }
        break; /* 'F' 04: no reply specified, none sent */
    case 'L':
        if (p[0] == 1 && p[1] < KL_LOG) {
            const struct kl_log_entry *e = &b->log[p[1]];
            r[0] = 1; r[1] = p[1];
            r[2] = e->marker; r[3] = e->code; r[4] = e->hour; r[5] = e->minute;
            r[6] = e->day; r[7] = e->month;
            reply(s, 'L', r, 8);
        } else if (p[0] == 3) {
            memset(b->log, 0, sizeof b->log); /* the log is cleared, echo 03 */
            r[0] = 3; r[1] = 0;
            reply(s, 'L', r, 2);
        }
        break;
    default: break;
    }
}

/* ---- the bridge's io ----------------------------------------------------------- */

static void io_send(void *ctx, enum kl_port port, const uint8_t *d, size_t n)
{
    struct sim *s = ctx;
    transmit(s, port == KL_PORT_TFT ? P_U1 : P_U2, d, n);
}

static void io_relays(void *ctx, bool on)
{
    ((struct sim *)ctx)->bridge_relays = on;
}

static void io_frame(void *ctx, enum kl_src src, const uint8_t *raw, size_t n, bool ok,
                     uint64_t now)
{
    struct sim *s = ctx;
    (void)raw; (void)n; (void)ok; (void)now;
    if (src == KL_SRC_ESP) {
        s->esp_sent_at = s->now;
        s->esp_frames++;
        if (s->tft.bulk) {
            s->esp_frames_in_bulk++;
        }
    }
}

static void io_job(void *ctx, const struct kl_job *j, enum kl_job_result r, int v)
{
    struct sim *s = ctx;
    s->last_job_id = j->id;
    s->last_job_result = r;
    s->last_job_value = v;
    s->jobs_done++;
}

static void io_changed(void *ctx, unsigned ch, int idx)
{
    (void)ctx; (void)ch; (void)idx;
}

static void io_mode(void *ctx, enum kl_mode m, const char *why)
{
    struct sim *s = ctx;
    (void)why;
    s->mode_changes++;
    s->last_mode = m;
}

static const struct kl_bus_io IO = { io_send, io_relays, io_frame, io_job, io_changed, io_mode };

/* ---- main loop ------------------------------------------------------------------ */

void sim_init(struct sim *s, bool tft_bulk_read)
{
    struct sim_board *b;

    memset(s, 0, sizeof *s);
    s->now = 1000;
    b = &s->board;
    for (unsigned i = 0; i < KL_SETTINGS; i++) {
        b->set[i] = (struct kl_setting){ (uint8_t)(10 + i % 50), 0, 100, 0, 0 };
    }
    b->set[13] = (struct kl_setting){ 50, 25, 80, 0, 0 };  /* Fremløb maksimum */
    b->set[30] = (struct kl_setting){ 0x01, 0, 0xFF, KL_TYPE_U16, 0 };
    b->set[31] = (struct kl_setting){ 0x2C, 0, 0xFF, 0, 0 };
    for (unsigned i = 0; i < 10; i++) {
        b->temp[i] = (uint16_t)(200 + 10 * i);
    }
    b->temp[5] = 0xFFFF - 52;           /* Ude -5.2 */
    b->refrig[0] = 0xFFFF - 312;        /* Sugerør -3.12 */
    b->refrig[1] = 2850;
    b->refrig[2] = 6012;
    b->refrig[5] = 4140;                /* COP 4.14 */
    for (unsigned i = 0; i < KL_CALENDARS; i++) {
        b->calendar[i] = 0x00FF00FFu;  /* what the 's' bulk read always reported */
    }
    s->tft.cal_wcal = 1;
    {   /* the read-outs on the heat pump, 2026-11-13 23:4x (docs §5 'G') */
        static const uint16_t g[KL_G18] = { 737, 2819, 902, 4309, 9355, 2603, 534, 3149, 368,
                                            535, 5082, 2, 0, 571, 0, 6411, 0, 3, 2096 };
        memcpy(b->g18, g, sizeof g);
    }
    b->refrig[7] = 5230;                /* 5.23 kW */
    b->op_status = 3;
    b->alarm_words[2] = 1u << (16 + 3); /* alarm 3 */
    b->status10[1] = 352;
    b->status10[2] = ~37u;              /* Behov -3.7 */
    for (unsigned i = 0; i < KL_LOG; i++) {
        b->log[i] = (struct kl_log_entry){ (uint8_t)(i == 4 ? 0 : 1), (uint8_t)(0x50 + i),
                                           (uint8_t)i, 30, 9, 11 };
    }
    s->tft.rr = 1;
    s->tft.bulk = tft_bulk_read;
    kl_parser_init(&s->tft_ps);
    kl_parser_init(&s->board_ps);
    kl_model_init(&s->m);
    kl_bus_init(&s->bus, &s->m, &IO, s);
}

static void deliver(struct sim *s, int to, uint8_t byte, uint64_t t)
{
    enum kl_pres r;

    switch (to) {
    case P_TFT:
        r = kl_parser_feed(&s->tft_ps, byte, t);
        if (r == KL_P_FRAME && s->tft_ps.f.addr == KL_ADDR_TFT) {
            tft_on_reply(s, &s->tft_ps.f);
        }
        break;
    case P_BOARD:
        r = kl_parser_feed(&s->board_ps, byte, t);
        if (r == KL_P_FRAME && s->board_ps.f.addr == KL_ADDR_BOARD) {
            board_on_request(s, &s->board_ps.f);
        }
        break;
    case P_U1: kl_bus_rx(&s->bus, KL_PORT_TFT, &byte, 1, t); break;
    case P_U2: kl_bus_rx(&s->bus, KL_PORT_BOARD, &byte, 1, t); break;
    default: break;
    }
}

static void wire(struct sim *s)
{
    for (;;) {
        struct sim_tx *x = NULL;
        uint64_t tmin = UINT64_MAX;

        for (unsigned i = 0; i < SIM_MAX_TX; i++) {
            struct sim_tx *c = &s->tx[i];
            uint64_t t;
            if (!c->used) continue;
            t = c->start + (uint64_t)(c->done + 1u) * SIM_BYTE_US;
            if (t <= s->now && t < tmin) {
                tmin = t;
                x = c;
            }
        }
        if (!x) {
            return;
        }
        {
            uint8_t byte = (uint8_t)(x->d[x->done] ^ (x->corrupt ? 0x5Au : 0u));
            for (int to = 0; to < P_COUNT; to++) {
                if (to != x->sender && seg_of(s, to) == x->seg) {
                    deliver(s, to, byte, tmin);
                }
            }
        }
        if (++x->done >= x->n) {
            x->used = false;
        }
    }
}

void sim_run(struct sim *s, uint64_t us)
{
    uint64_t end = s->now + us;

    while (s->now < end) {
        s->now += SIM_STEP_US;
        wire(s);
        if (s->board_reply_n && s->now >= s->board_reply_at) {
            transmit(s, P_BOARD, s->board_reply, s->board_reply_n);
            s->board_reply_n = 0;
        }
        if (s->g18_reply_n && s->now >= s->g18_reply_at) {
            transmit(s, P_BOARD, s->g18_reply, s->g18_reply_n);
            s->g18_reply_n = 0;
        }
        tft_tick(s);
        kl_bus_tick(&s->bus, s->now);
    }
}

bool sim_run_job(struct sim *s, uint32_t id, uint64_t max_us)
{
    uint64_t end = s->now + max_us;

    while (s->now < end) {
        sim_run(s, 1000);
        if (s->jobs_done && s->last_job_id == id) {
            return true;
        }
    }
    return false;
}
