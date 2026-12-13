#include "kl_json.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

/* ---- writer ---------------------------------------------------------------- */

void kl_jw_init(struct kl_jw *w, char *buf, size_t cap,
                void (*flush)(void *ctx, const char *d, size_t n), void *fctx)
{
    memset(w, 0, sizeof *w);
    w->buf = buf;
    w->cap = cap;
    w->flush = flush;
    w->fctx = fctx;
}

static void put(struct kl_jw *w, const char *s, size_t n)
{
    while (n && !w->err) {
        size_t room = w->cap - 1 - w->len; /* keep one byte for the NUL */
        size_t k = n < room ? n : room;

        memcpy(w->buf + w->len, s, k);
        w->len += k;
        s += k;
        n -= k;
        if (n) {
            if (!w->flush || w->len == 0) {
                w->err = true;
                return;
            }
            w->flush(w->fctx, w->buf, w->len);
            w->len = 0;
        }
    }
}

void kl_jw_raw(struct kl_jw *w, const char *s)
{
    put(w, s, strlen(s));
}

size_t kl_jw_end(struct kl_jw *w)
{
    if (w->err) {
        if (w->cap) {
            w->buf[0] = '\0';
        }
        return 0;
    }
    w->buf[w->len] = '\0';
    if (w->flush && w->len) {
        w->flush(w->fctx, w->buf, w->len);
        w->len = 0;
        w->buf[0] = '\0';
    }
    return w->len;
}

static void str_body(struct kl_jw *w, const char *s)
{
    put(w, "\"", 1);
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        char esc[8];

        if (c == '"' || c == '\\') {
            esc[0] = '\\';
            esc[1] = (char)c;
            put(w, esc, 2);
        } else if (c < 0x20) {
            snprintf(esc, sizeof esc, "\\u%04x", c);
            put(w, esc, 6);
        } else {
            put(w, (const char *)&c, 1);
        }
    }
    put(w, "\"", 1);
}

static void key(struct kl_jw *w, const char *k)
{
    uint32_t bit = 1u << (w->depth & 31u);

    if (w->commas & bit) {
        put(w, ",", 1);
    }
    w->commas |= bit;
    if (k) {
        str_body(w, k);
        put(w, ":", 1);
    }
}

static void jopen(struct kl_jw *w, const char *k, const char *c)
{
    key(w, k);
    put(w, c, 1);
    w->depth++;
    w->commas &= ~(1u << (w->depth & 31u));
}

static void jclose(struct kl_jw *w, const char *c)
{
    w->commas &= ~(1u << (w->depth & 31u));
    if (w->depth) {
        w->depth--;
    }
    put(w, c, 1);
}

void kl_jw_obj(struct kl_jw *w, const char *k) { jopen(w, k, "{"); }
void kl_jw_obj_end(struct kl_jw *w) { jclose(w, "}"); }
void kl_jw_arr(struct kl_jw *w, const char *k) { jopen(w, k, "["); }
void kl_jw_arr_end(struct kl_jw *w) { jclose(w, "]"); }

void kl_jw_int(struct kl_jw *w, const char *k, long v)
{
    char b[24];
    int n = snprintf(b, sizeof b, "%ld", v);

    key(w, k);
    put(w, b, (size_t)n);
}

void kl_jw_uint(struct kl_jw *w, const char *k, unsigned long v)
{
    char b[24];
    int n = snprintf(b, sizeof b, "%lu", v);

    key(w, k);
    put(w, b, (size_t)n);
}

/* Fixed point without floating point: v = 1234, d = 2 -> 12.34; -5, 1 -> -0.5 */
void kl_jw_fixed(struct kl_jw *w, const char *k, long v, unsigned d)
{
    char b[32];
    unsigned long div = 1, a = v < 0 ? 0ul - (unsigned long)v : (unsigned long)v;
    int n;

    for (unsigned i = 0; i < d; i++) {
        div *= 10u;
    }
    if (d == 0) {
        n = snprintf(b, sizeof b, "%ld", v);
    } else {
        n = snprintf(b, sizeof b, "%s%lu.%0*lu", v < 0 ? "-" : "", a / div, (int)d, a % div);
    }
    key(w, k);
    put(w, b, (size_t)n);
}

void kl_jw_bool(struct kl_jw *w, const char *k, bool v)
{
    key(w, k);
    kl_jw_raw(w, v ? "true" : "false");
}

void kl_jw_null(struct kl_jw *w, const char *k)
{
    key(w, k);
    kl_jw_raw(w, "null");
}

void kl_jw_str(struct kl_jw *w, const char *k, const char *s)
{
    key(w, k);
    str_body(w, s);
}

/* ---- state ------------------------------------------------------------------ */

/* pump speed in tenths of a percent, as the display shows it: 100 - v/4095, rounded */
static long pump_pct10(uint16_t v)
{
    long x = v > 4095u ? 0 : 4095L - (long)v;

    return (x * 1000L + 2047L) / 4095L;
}

static bool seen(const struct kl_model *m, enum kl_group g)
{
    return m->seen_us[g] != 0;
}

static void fixed_or_null(struct kl_jw *w, const char *k, bool ok, long v, unsigned d)
{
    if (ok) {
        kl_jw_fixed(w, k, v, d);
    } else {
        kl_jw_null(w, k);
    }
}

static void u16_array(struct kl_jw *w, const char *k, const uint16_t *v, unsigned n)
{
    kl_jw_arr(w, k);
    for (unsigned i = 0; i < n; i++) {
        kl_jw_uint(w, NULL, v[i]);
    }
    kl_jw_arr_end(w);
}

static void u32_array(struct kl_jw *w, const char *k, const uint32_t *v, unsigned n)
{
    kl_jw_arr(w, k);
    for (unsigned i = 0; i < n; i++) {
        kl_jw_uint(w, NULL, v[i]);
    }
    kl_jw_arr_end(w);
}

static long ago_s(uint64_t now, uint64_t t)
{
    return t ? (long)((now - t) / 1000000u) : -1;
}

/* Names in the order of temp[0..7] (cloud.md §1.2) */
static const char *const TEMP_KEYS[8] = {
    "varme_frem", "varme_retur", "system_frem", "vv_top",
    "vv_bund", "ude", "brine_frem", "brine_retur",
};
static const char *const REFRIG_KEYS[3] = { "sugeroer", "vaeske", "trykroer" };

static void values(struct kl_jw *w, const struct kl_model *m)
{
    bool t = seen(m, KL_G_TEMP), r = seen(m, KL_G_REFRIG), p = seen(m, KL_G_PERF);
    bool s10 = seen(m, KL_G_STATUS10), pwm = seen(m, KL_G_PWM);

    kl_jw_obj(w, "values");
    for (unsigned i = 0; i < 8; i++) {
        fixed_or_null(w, TEMP_KEYS[i], t, kl_signed15(m->temp[i]), 1);
    }
    fixed_or_null(w, "temp_8", t, kl_signed15(m->temp[8]), 1);
    fixed_or_null(w, "temp_9", r, kl_signed15(m->temp[9]), 1);
    /* the mean of the two tank sensors, as the Home Assistant integration shows "VV" */
    fixed_or_null(w, "vv_middel", t,
                  (kl_signed15(m->temp[3]) + kl_signed15(m->temp[4])) * 5L, 2);
    for (unsigned i = 0; i < 3; i++) {
        fixed_or_null(w, REFRIG_KEYS[i], r, kl_signed15(m->refrig[i]), 2);
    }
    fixed_or_null(w, "tryk_1", r, m->refrig[3], 2);
    fixed_or_null(w, "tryk_2", r, m->refrig[4], 2);
    fixed_or_null(w, "cop", p, m->refrig[5], 3);
    fixed_or_null(w, "scop", p, m->refrig[6], 3);
    fixed_or_null(w, "varmeeffekt", p, m->refrig[7], 3);
    fixed_or_null(w, "vv", s10, (long)m->status10[0], 1);
    fixed_or_null(w, "oensket_fremloeb", s10, (long)m->status10[1], 1);
    fixed_or_null(w, "behov", s10, kl_demand(m->status10[2]), 1);
    /* 'B' 01 02 (rs485_protocol.md §5 'B'), matched against the display's
     * "Udlæsninger" pages 2026-11-13: word 1 = heating pump, 2 = brine (cold) pump,
     * shown as 100 - v/4095 % (inverted 12-bit PWM); word 3 = compressor speed, rpm.
     * Word 0 is not identified (0 so far): raw share of 4095. */
    fixed_or_null(w, "pwm_1", pwm, (long)m->pwm[0] * 1000L / 4095L, 1);
    fixed_or_null(w, "varmepumpe_hastighed", pwm, pump_pct10(m->pwm[1]), 1);
    fixed_or_null(w, "koldpumpe_hastighed", pwm, pump_pct10(m->pwm[2]), 1);
    fixed_or_null(w, "kompressor_hastighed", pwm, (long)m->pwm[3], 0);
    /* 'G' 18 read-outs (docs §5 'G'): the rows of the TFT's "Udlæsninger" 3/4 that
     * are not above already. x100; temperatures in the board's signed form (I). */
    {
        bool g = seen(m, KL_G_G18);
        const uint16_t *q = m->g18;

        fixed_or_null(w, "exv_aabning", g, (long)q[5], 2);
        fixed_or_null(w, "overhedning", g, kl_signed15(q[6]), 2);
        fixed_or_null(w, "fordampning_temp", g, kl_signed15(q[8]), 2);
        fixed_or_null(w, "komp_overhedning", g, kl_signed15(q[9]), 2);
        fixed_or_null(w, "kondensering_temp", g, kl_signed15(q[10]), 2);
        fixed_or_null(w, "inverter_stroem", g, (long)q[12], 2);
        fixed_or_null(w, "kompressor_stroem", g, (long)q[13], 2);
        fixed_or_null(w, "inverter_ipm_temp", g, kl_signed15(q[15]), 2);
        fixed_or_null(w, "inverter_motor_temp", g, kl_signed15(q[16]), 2);
        fixed_or_null(w, "sec_status", g, (long)q[11], 0);
        fixed_or_null(w, "drev_hast_status", g, (long)q[14], 0);
        fixed_or_null(w, "hastighed_status", g, (long)q[17], 0);
        fixed_or_null(w, "drev_status", g, (long)q[18], 0);
    }
    kl_jw_obj_end(w);
}

static void alarms(struct kl_jw *w, const struct kl_model *m)
{
    bool ok = seen(m, KL_G_ALARMS);

    kl_jw_obj(w, "alarms");
    if (!ok) {
        kl_jw_null(w, "active");
        kl_jw_null(w, "any");
    } else {
        bool any = false;

        kl_jw_arr(w, "active");
        for (unsigned n = 0; n < KL_ALARMS_MAX; n++) {
            if (kl_alarm_active(m, n)) {
                kl_jw_uint(w, NULL, n);
                any = true;
            }
        }
        kl_jw_arr_end(w);
        kl_jw_bool(w, "any", any);
    }
    /* A1..A4 exactly as klimaDan/alarm publishes them (A1 masked, cloud.md §1.4) */
    kl_jw_arr(w, "words");
    kl_jw_uint(w, NULL, m->alarm_words[2] & 0xFFFF0000u);
    for (unsigned i = 3; i < 6; i++) {
        kl_jw_uint(w, NULL, m->alarm_words[i]);
    }
    kl_jw_arr_end(w);
    kl_jw_obj_end(w);
}

static void stats(struct kl_jw *w, const struct kl_bus *b, uint64_t now)
{
    const struct kl_bus_stats *s = &b->st;

    kl_jw_obj(w, "bus");
    kl_jw_str(w, "mode", kl_mode_name(b->mode));
    kl_jw_bool(w, "mode_pending", b->mode_pending);
    kl_jw_uint(w, "queued", b->q_len);
    kl_jw_int(w, "last_rx_ms", b->last_rx_us ? (long)((now - b->last_rx_us) / 1000u) : -1);
    kl_jw_uint(w, "frames_tft", s->frames_tft);
    kl_jw_uint(w, "frames_board", s->frames_board);
    kl_jw_uint(w, "bad_crc", s->bad_crc);
    kl_jw_uint(w, "junk", s->junk);
    kl_jw_uint(w, "sent", s->sent);
    kl_jw_uint(w, "replies", s->replies);
    kl_jw_uint(w, "timeouts", s->timeouts);
    kl_jw_uint(w, "late", s->late);
    kl_jw_uint(w, "collisions", s->collisions);
    kl_jw_uint(w, "forwarded", s->forwarded);
    kl_jw_uint(w, "held", s->held);
    kl_jw_uint(w, "failsafe", s->failsafe);
    kl_jw_uint(w, "time_rewrites", s->time_rewrites);
    kl_jw_str(w, "time_source", b->time_fn ? "bridge" : "display");
    kl_jw_obj_end(w);
}

void kl_json_state(struct kl_jw *w, const struct kl_model *m, const struct kl_bus *b,
                   const struct kl_ext *x)
{
    uint64_t now = x->now_us;

    kl_jw_obj(w, NULL);
    kl_jw_str(w, "t", "state");
    kl_jw_uint(w, "uptime_s", (unsigned long)(now / 1000000u));
    kl_jw_str(w, "fw", x->fw_version ? x->fw_version : "");
    kl_jw_str(w, "board", x->board ? x->board : "");
    kl_jw_str(w, "mac", x->mac ? x->mac : "");
    kl_jw_obj(w, "relays");
    kl_jw_bool(w, "bridge", b->mode == KL_MODE_BRIDGE);
    kl_jw_bool(w, "sg1", x->sg1);
    kl_jw_bool(w, "sg2", x->sg2);
    kl_jw_obj_end(w);
    kl_jw_obj(w, "wifi");
    kl_jw_bool(w, "ap", x->wifi_ap);
    kl_jw_int(w, "rssi", x->rssi);
    kl_jw_obj_end(w);
    stats(w, b, now);

    kl_jw_obj(w, "status");
    if (seen(m, KL_G_STATUS)) {
        kl_jw_uint(w, "code", m->op_status);
        kl_jw_str(w, "name", kl_status_name(m->op_status));
    } else {
        kl_jw_null(w, "code");
        kl_jw_null(w, "name");
    }
    kl_jw_obj_end(w);

    values(w, m);
    alarms(w, m);

    if (seen(m, KL_G_TFTTIME)) {
        char t[32];
        const struct kl_time *c = &m->tft_time;
        snprintf(t, sizeof t, "20%02u-%02u-%02u %02u:%02u:%02u", c->year % 100u, c->month % 100u,
                 c->day % 100u, c->hour % 100u, c->min % 100u, c->sec % 100u);
        kl_jw_str(w, "tft_time", t);
    } else {
        kl_jw_null(w, "tft_time");
    }

    /* the bridge's own clock (SNTP once synced): what the board's calendars
     * actually run on when the 'X' rewrite is active */
    {
        time_t now_t = time(NULL);
        if (now_t >= 1767225600) {                 /* 2026-01-01: SNTP has landed */
            struct tm *tm = localtime(&now_t);     /* called under the app lock */
            char t[32];

            if (tm && strftime(t, sizeof t, "%Y-%m-%d %H:%M:%S", tm)) {
                kl_jw_str(w, "bridge_time", t);
            } else {
                kl_jw_null(w, "bridge_time");
            }
        } else {
            kl_jw_null(w, "bridge_time");
        }
    }

    /* everything else as received, for the page's detail view and later decoding */
    kl_jw_obj(w, "raw");
    u16_array(w, "temp", m->temp, 10);
    u16_array(w, "refrig", m->refrig, 17);
    u32_array(w, "status10", m->status10, 12);
    u32_array(w, "alarm_words", m->alarm_words, 6);
    u32_array(w, "o_extra", m->o_extra, 3);
    u32_array(w, "counters", m->counters, 20);
    u16_array(w, "c10", m->c10, 20);
    u16_array(w, "pwm", m->pwm, 4);
    kl_jw_uint(w, "output_mask", m->output_mask);
    kl_jw_uint(w, "output_bits", m->output_bits);
    kl_jw_uint(w, "io_flags", m->io_flags);
    kl_jw_uint(w, "status_aux1", m->status_aux1);
    kl_jw_uint(w, "status_aux2", m->status_aux2);
    u16_array(w, "s10a", m->s10a, 8);
    u16_array(w, "s10b", m->s10b, 8);
    u16_array(w, "g18", m->g18, KL_G18);
    kl_jw_arr(w, "version");
    for (unsigned i = 0; i < 4; i++) {
        kl_jw_uint(w, NULL, m->version[i]);
    }
    kl_jw_arr_end(w);
    kl_jw_obj(w, "age_s");
    {
        static const char *const g[KL_G_COUNT] = {
            "temp", "refrig", "perf", "a0104", "outbits", "status", "ioflags", "outmask",
            "pwm", "counters", "c10", "alarms", "oextra", "status10", "s10", "service",
            "calendar", "log", "version", "tft_time", "g18",
        };
        for (unsigned i = 0; i < KL_G_COUNT; i++) {
            kl_jw_int(w, g[i], ago_s(now, m->seen_us[i]));
        }
    }
    kl_jw_obj_end(w);
    kl_jw_obj_end(w);
    kl_jw_obj_end(w);
}

void kl_json_settings(struct kl_jw *w, const struct kl_model *m, uint64_t now_us)
{
    kl_jw_obj(w, NULL);
    kl_jw_str(w, "t", "settings");
    kl_jw_arr(w, "settings");
    for (unsigned i = 0; i < KL_SETTINGS; i++) {
        const struct kl_setting *s = &m->set[i];

        if (!s->seen_us) {
            kl_jw_null(w, NULL);
            continue;
        }
        kl_jw_obj(w, NULL);
        kl_jw_uint(w, "v", s->v);
        kl_jw_uint(w, "min", s->min);
        kl_jw_uint(w, "max", s->max);
        kl_jw_uint(w, "type", s->type);
        kl_jw_int(w, "age_s", ago_s(now_us, s->seen_us));
        kl_jw_obj_end(w);
    }
    kl_jw_arr_end(w);
    kl_jw_arr(w, "calendar");
    for (unsigned i = 0; i < KL_CALENDARS; i++) {
        kl_jw_uint(w, NULL, m->calendar[i]);
    }
    kl_jw_arr_end(w);
    kl_jw_obj_end(w);
}

void kl_json_alarmlog(struct kl_jw *w, const struct kl_model *m, bool fetching)
{
    kl_jw_obj(w, NULL);
    kl_jw_str(w, "t", "alarmlog");
    kl_jw_bool(w, "fetching", fetching);
    kl_jw_bool(w, "complete", m->log_seen == (1u << KL_LOG) - 1u);
    /* slots as received, [marker, code, hour, minute, day, month]; marker 0 is the
     * next slot to be overwritten (setAlarmLog layout, cloud.md §1.10) */
    kl_jw_arr(w, "slots");
    for (unsigned i = 0; i < KL_LOG; i++) {
        const struct kl_log_entry *e = &m->log[i];

        if (!(m->log_seen & (1u << i))) {
            kl_jw_null(w, NULL);
            continue;
        }
        kl_jw_arr(w, NULL);
        kl_jw_uint(w, NULL, e->marker);
        kl_jw_uint(w, NULL, e->code);
        kl_jw_uint(w, NULL, e->hour);
        kl_jw_uint(w, NULL, e->minute);
        kl_jw_uint(w, NULL, e->day);
        kl_jw_uint(w, NULL, e->month);
        kl_jw_arr_end(w);
    }
    kl_jw_arr_end(w);
    kl_jw_obj_end(w);
}

void kl_json_frame(struct kl_jw *w, uint64_t t_us, enum kl_src src, const uint8_t *raw,
                   size_t n, bool ok)
{
    static const char *const names[] = { "tft", "board", "esp" };
    char hex[2 * KL_FRAME_MAX + 1];
    size_t k = 0;

    for (size_t i = 0; i < n && i < KL_FRAME_MAX; i++) {
        static const char digits[] = "0123456789abcdef";
        hex[k++] = digits[raw[i] >> 4];
        hex[k++] = digits[raw[i] & 15];
    }
    hex[k] = '\0';
    kl_jw_obj(w, NULL);
    kl_jw_str(w, "t", "frame");
    kl_jw_uint(w, "ms", (unsigned long)(t_us / 1000u));
    kl_jw_str(w, "src", names[src <= KL_SRC_ESP ? src : 0]);
    kl_jw_bool(w, "ok", ok);
    kl_jw_str(w, "hex", hex);
    kl_jw_obj_end(w);
}
