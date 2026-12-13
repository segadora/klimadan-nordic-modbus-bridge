/* Host tests of the hardware-independent core (firmware/core) against the bus
 * simulator (sim.c). Run with `make -C firmware test`. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kl_bus.h"
#include "kl_frame.h"
#include "kl_json.h"
#include "kl_jparse.h"
#include "kl_logring.h"
#include "kl_model.h"
#include "sim.h"

static int failures, checks;

#define CHECK(c) do { checks++; if (!(c)) { failures++; \
    fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #c); } } while (0)
#define CHECK_EQ(a, b) do { long long a_ = (long long)(a), b_ = (long long)(b); checks++; \
    if (a_ != b_) { failures++; fprintf(stderr, "%s:%d: %s == %lld, expected %lld\n", \
    __FILE__, __LINE__, #a, a_, b_); } } while (0)
#define CHECK_STR(a, b) do { checks++; if (strcmp((a), (b))) { failures++; \
    fprintf(stderr, "%s:%d: got\n  %s\nexpected\n  %s\n", __FILE__, __LINE__, (a), (b)); } } while (0)
#define CHECK_HAS(hay, needle) do { checks++; if (!strstr((hay), (needle))) { failures++; \
    fprintf(stderr, "%s:%d: missing %s\n", __FILE__, __LINE__, (needle)); } } while (0)

/* ---- frame -------------------------------------------------------------------- */

static void test_frame(void)
{
    /* wire-confirmed write of setting 0 = OFF (klimadan-firmware rs485 capture):
     * 42 44 03 02 00 00 5e b2 */
    static const uint8_t off[] = { 0x42, 0x44, 0x03, 0x02, 0x00, 0x00, 0x5e, 0xb2 };
    uint8_t p[3] = { 2, 0, 0 }, out[16];
    struct kl_parser ps;
    size_t n = kl_frame_encode(out, sizeof out, KL_ADDR_BOARD, 'D', p, 3);
    enum kl_pres r = KL_P_NONE;

    CHECK_EQ(n, sizeof off);
    CHECK(memcmp(out, off, sizeof off) == 0);
    CHECK_EQ(kl_frame_encode(out, 7, KL_ADDR_BOARD, 'D', p, 3), 0);

    kl_parser_init(&ps);
    for (size_t i = 0; i < sizeof off; i++) {
        r = kl_parser_feed(&ps, off[i], 100 + i * 87);
    }
    CHECK_EQ(r, KL_P_FRAME);
    CHECK_EQ(ps.f.cmd, 'D');
    CHECK_EQ(ps.f.len, 3);
    CHECK_EQ(ps.raw_len, 8);

    /* junk before, then a 'T' frame */
    kl_parser_init(&ps);
    kl_parser_feed(&ps, 0x00, 1);
    kl_parser_feed(&ps, 0xFF, 2);
    n = kl_frame_encode(out, sizeof out, KL_ADDR_TFT, 'E', (const uint8_t[]){ 1, 3, 0, 0 }, 4);
    for (size_t i = 0; i < n; i++) {
        r = kl_parser_feed(&ps, out[i], 10);
    }
    CHECK_EQ(r, KL_P_FRAME);
    CHECK_EQ(ps.f.addr, KL_ADDR_TFT);
    CHECK_EQ(ps.junk, 2);

    /* bad CRC */
    out[n - 1] ^= 1;
    for (size_t i = 0; i < n; i++) {
        r = kl_parser_feed(&ps, out[i], 20);
    }
    CHECK_EQ(r, KL_P_BAD_CRC);

    /* a false start on a stray 'B' is dropped after the gap; the next frame is intact */
    kl_parser_init(&ps);
    kl_parser_feed(&ps, KL_ADDR_BOARD, 0);
    kl_parser_feed(&ps, 0x44, 87);
    kl_parser_feed(&ps, 0x40, 174);  /* claims 64 payload bytes */
    for (size_t i = 0; i < sizeof off; i++) {
        r = kl_parser_feed(&ps, off[i], 20000 + i * 87);
    }
    CHECK_EQ(r, KL_P_FRAME);
    CHECK_EQ(ps.f.len, 3);
}

/* ---- model -------------------------------------------------------------------- */

static unsigned apply(struct kl_model *m, uint8_t addr, uint8_t cmd, const uint8_t *p,
                      uint8_t len, int *idx)
{
    struct kl_frame f = { addr, cmd, len, { 0 } };
    memcpy(f.p, p, len);
    return kl_model_apply(m, &f, 1000, idx);
}

static void test_model(void)
{
    struct kl_model m;
    int idx;

    kl_model_init(&m);
    /* 'A' 01 00: five temperatures, the second negative (-5.2) */
    CHECK_EQ(apply(&m, 'T', 'A', (const uint8_t[]){ 1, 0, 0x01, 0xC5, 0xFF, 0xCB, 0, 1, 0, 2,
                                                    0, 3 }, 12, NULL), KL_CH_VALUES);
    CHECK_EQ(m.temp[0], 453);
    CHECK_EQ(kl_signed15(m.temp[1]), -52);
    CHECK(m.seen_us[KL_G_TEMP] == 1000);
    /* 'A' 01 03: COP etc. into refrig[5..8], [10], [11] */
    apply(&m, 'T', 'A', (const uint8_t[]){ 1, 3, 0x10, 0x2C, 0, 6, 0x14, 0x6E, 0, 8, 0, 10,
                                           0, 11 }, 14, NULL);
    CHECK_EQ(m.refrig[5], 4140);
    CHECK_EQ(m.refrig[7], 5230);
    CHECK_EQ(m.refrig[11], 11);
    /* short frame ignored */
    CHECK_EQ(apply(&m, 'T', 'A', (const uint8_t[]){ 1, 2, 0 }, 3, NULL), 0);
    /* 'D' 01 i val min max type */
    CHECK_EQ(apply(&m, 'T', 'D', (const uint8_t[]){ 1, 13, 55, 25, 80, 0 }, 6, &idx),
             KL_CH_SETTING);
    CHECK_EQ(idx, 13);
    CHECK_EQ(m.set[13].v, 55);
    CHECK_EQ(m.set[13].max, 80);
    CHECK(m.set[13].seen_us != 0);
    /* 16-bit 'D' 02 echo: both bytes, limits untouched */
    apply(&m, 'T', 'D', (const uint8_t[]){ 2, 30, 0x01, 0x2C }, 4, &idx);
    CHECK_EQ(m.set[30].v, 1);
    CHECK_EQ(m.set[31].v, 0x2C);
    CHECK(m.set[30].seen_us == 0);
    /* 'E' 01 status */
    apply(&m, 'T', 'E', (const uint8_t[]){ 1, 3, 7, 8 }, 4, NULL);
    CHECK_EQ(m.op_status, 3);
    CHECK_STR(kl_status_name(m.op_status), "varme");
    CHECK_STR(kl_status_name(42), "unknown");
    /* 'O' 00 1: alarm words 2, 3 -> alarm 3 = bit 19 of word 2 */
    CHECK_EQ(apply(&m, 'T', 'O', (const uint8_t[]){ 0, 1, 0, 0x08, 0, 0, 0, 0, 0, 2 }, 10, NULL),
             KL_CH_VALUES | KL_CH_ALARMS);
    CHECK(kl_alarm_active(&m, 3));
    CHECK(!kl_alarm_active(&m, 2));
    CHECK(kl_alarm_active(&m, 17)); /* bit 1 of word 3: the F 03 0x11 case of dialog 5 */
    /* 'O' 00 4 goes to o_extra, not out of bounds */
    apply(&m, 'T', 'O', (const uint8_t[]){ 0, 4, 0, 0, 0, 9 }, 6, NULL);
    CHECK_EQ(m.o_extra[1], 9);
    /* 'O' 0A 1 -> status10[2], [3]; demand one's complement */
    apply(&m, 'T', 'O', (const uint8_t[]){ 0x0A, 1, 0xFF, 0xFF, 0xFF, 0xDA, 0, 0, 0, 1 }, 10, NULL);
    CHECK_EQ(kl_demand(m.status10[2]), -37);
    CHECK_EQ(kl_demand(370), 370);
    /* 'L' 01 */
    CHECK_EQ(apply(&m, 'T', 'L', (const uint8_t[]){ 1, 4, 0, 0x53, 12, 30, 9, 11 }, 8, &idx),
             KL_CH_LOG);
    CHECK_EQ(idx, 4);
    CHECK_EQ(m.log[4].code, 0x53);
    CHECK_EQ(m.log_seen, 1u << 4);
    /* 's' bulk: setting 0x10 - 3 = 13, temps, alarm word, calendar */
    apply(&m, 'T', 's', (const uint8_t[]){ 0x10, 60, 25, 80, 0 }, 5, &idx);
    CHECK_EQ(idx, 13);
    CHECK_EQ(m.set[13].v, 60);
    apply(&m, 'T', 's', (const uint8_t[]){ 0x76, 0x01, 0x00 }, 3, NULL);
    CHECK_EQ(m.temp[5], 256);
    apply(&m, 'T', 's', (const uint8_t[]){ 0x9A, 0, 0xFF, 0, 0xFF }, 5, NULL);
    CHECK_EQ(m.calendar[1], 0x00FF00FFu);
    apply(&m, 'T', 's', (const uint8_t[]){ 0x01, 'S', 'E', 'R', 'I', 'A', 'L', '1', '2', '3' }, 10,
          NULL);
    CHECK_STR(m.str9, "SERIAL123");
    /* the TFT's 'X': its clock; other TFT requests change nothing */
    apply(&m, 'B', 'X', (const uint8_t[]){ 1, 5, 16, 22, 9, 11, 26, 1 }, 8, NULL);
    CHECK_EQ(m.tft_time.hour, 22);
    CHECK_EQ(apply(&m, 'B', 'D', (const uint8_t[]){ 2, 13, 0 }, 3, NULL), 0);
    CHECK_EQ(m.set[13].v, 60);
}

/* ---- json ----------------------------------------------------------------------- */

struct sink { char out[200000]; size_t n; unsigned calls; };

static void sink_flush(void *ctx, const char *d, size_t n)
{
    struct sink *s = ctx;
    if (s->n + n < sizeof s->out) {
        memcpy(s->out + s->n, d, n);
        s->n += n;
        s->out[s->n] = '\0';
    }
    s->calls++;
}

static void test_json(void)
{
    char buf[512];
    struct kl_jw w;
    static struct sink sk;
    static struct kl_model m;
    static struct kl_bus b;

    kl_jw_init(&w, buf, sizeof buf, NULL, NULL);
    kl_jw_obj(&w, NULL);
    kl_jw_fixed(&w, "a", 453, 1);
    kl_jw_fixed(&w, "b", -52, 1);
    kl_jw_fixed(&w, "c", -5, 2);
    kl_jw_fixed(&w, "d", 4140, 3);
    kl_jw_fixed(&w, "e", 7, 0);
    kl_jw_arr(&w, "f");
    kl_jw_null(&w, NULL);
    kl_jw_obj(&w, NULL);
    kl_jw_bool(&w, "x", true);
    kl_jw_obj_end(&w);
    kl_jw_uint(&w, NULL, 4294967295ul);
    kl_jw_arr_end(&w);
    kl_jw_str(&w, "g", "q\"\\\n");
    kl_jw_obj_end(&w);
    CHECK(kl_jw_end(&w) > 0);
    CHECK_STR(buf, "{\"a\":45.3,\"b\":-5.2,\"c\":-0.05,\"d\":4.140,\"e\":7,"
                   "\"f\":[null,{\"x\":true},4294967295],\"g\":\"q\\\"\\\\\\u000a\"}");

    /* overflow without a flush callback */
    kl_jw_init(&w, buf, 8, NULL, NULL);
    kl_jw_str(&w, NULL, "too long for eight");
    CHECK_EQ(kl_jw_end(&w), 0);
    CHECK(w.err);

    /* state: nulls before anything was received, values after */
    kl_model_init(&m);
    memset(&b, 0, sizeof b);
    b.m = &m;
    {
        struct kl_ext x = { .now_us = 5000000, .sg1 = true, .rssi = -60, .fw_version = "t",
                            .board = "pcb", .mac = "b0:3f:d3:2c:cd:00" };
        sk.n = 0;
        kl_jw_init(&w, buf, sizeof buf, sink_flush, &sk);
        kl_json_state(&w, &m, &b, &x);
        kl_jw_end(&w);
        CHECK(!w.err);
        CHECK(sk.calls > 1); /* came out in chunks */
        CHECK_HAS(sk.out, "\"varme_frem\":null");
        CHECK_HAS(sk.out, "\"status\":{\"code\":null,\"name\":null}");
        CHECK_HAS(sk.out, "\"sg1\":true");
        CHECK_HAS(sk.out, "\"board\":\"pcb\",\"mac\":\"b0:3f:d3:2c:cd:00\"");
        CHECK_HAS(sk.out, "\"active\":null");

        apply(&m, 'T', 'A', (const uint8_t[]){ 1, 0, 0x01, 0xC5, 0, 200, 0, 1, 0, 0xF0, 0, 0xE6 },
              12, NULL);
        apply(&m, 'T', 'A', (const uint8_t[]){ 1, 1, 0xFF, 0xCB, 0, 1, 0, 2, 0, 3 }, 10, NULL);
        apply(&m, 'T', 'A', (const uint8_t[]){ 1, 2, 0xFE, 0xC7, 0x0B, 0x22, 0, 3, 0, 150, 1, 44,
                                               0, 9 }, 14, NULL);
        apply(&m, 'T', 'A', (const uint8_t[]){ 1, 3, 0x10, 0x2C, 0x12, 0xC0, 0x14, 0x6E, 0, 0, 0,
                                               0, 0, 0 }, 14, NULL);
        apply(&m, 'T', 'O', (const uint8_t[]){ 0x0A, 0, 0, 0, 1, 0x7C, 0, 0, 1, 0x60 }, 10, NULL);
        apply(&m, 'T', 'O', (const uint8_t[]){ 0x0A, 1, 0xFF, 0xFF, 0xFF, 0xDA, 0, 0, 0, 0 }, 10,
              NULL);
        apply(&m, 'T', 'O', (const uint8_t[]){ 0, 1, 0, 0x08, 0, 0, 0, 0, 0, 2 }, 10, NULL);
        apply(&m, 'T', 'O', (const uint8_t[]){ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, 10, NULL);
        apply(&m, 'T', 'E', (const uint8_t[]){ 1, 3, 0, 0 }, 4, NULL);
        sk.n = 0;
        kl_jw_init(&w, buf, sizeof buf, sink_flush, &sk);
        kl_json_state(&w, &m, &b, &x);
        kl_jw_end(&w);
        CHECK_HAS(sk.out, "\"varme_frem\":45.3");
        CHECK_HAS(sk.out, "\"varme_retur\":20.0");
        CHECK_HAS(sk.out, "\"ude\":-5.2");
        CHECK_HAS(sk.out, "\"vv_middel\":23.50");
        CHECK_HAS(sk.out, "\"sugeroer\":-3.12");
        CHECK_HAS(sk.out, "\"vaeske\":28.50");
        CHECK_HAS(sk.out, "\"tryk_1\":1.50");
        CHECK_HAS(sk.out, "\"cop\":4.140");
        CHECK_HAS(sk.out, "\"scop\":4.800");
        CHECK_HAS(sk.out, "\"varmeeffekt\":5.230");
        CHECK_HAS(sk.out, "\"vv\":38.0");
        CHECK_HAS(sk.out, "\"oensket_fremloeb\":35.2");
        CHECK_HAS(sk.out, "\"behov\":-3.7");
        CHECK_HAS(sk.out, "\"status\":{\"code\":3,\"name\":\"varme\"}");
        CHECK_HAS(sk.out, "\"active\":[3,17],\"any\":true");
        CHECK_HAS(sk.out, "\"words\":[524288,2,0,0]");
        CHECK_HAS(sk.out, "\"pwm_1\":null");
        CHECK_HAS(sk.out, "\"kompressor_hastighed\":null");

        /* 'B' 01 02, the values on the display photo of 2026-11-13: heating pump 70 %,
         * brine pump 71 % (70.6), compressor 2122 rpm */
        apply(&m, 'T', 'B', (const uint8_t[]){ 1, 2, 0, 0, 0x04, 0xCD, 0x04, 0xB2, 0x08, 0x4A },
              10, NULL);
        sk.n = 0;
        kl_jw_init(&w, buf, sizeof buf, sink_flush, &sk);
        kl_json_state(&w, &m, &b, &x);
        kl_jw_end(&w);
        CHECK_HAS(sk.out, "\"pwm_1\":0.0,\"varmepumpe_hastighed\":70.0,"
                          "\"koldpumpe_hastighed\":70.6,\"kompressor_hastighed\":2122");
        CHECK_HAS(sk.out, "\"kompressor_stroem\":null");

        /* 'G' 18 replies as on the wire (docs §5 'G'): 54 47 04 18 r hi lo */
        CHECK_EQ(apply(&m, 'T', 'G', (const uint8_t[]){ 0x18, 13, 0x02, 0x3B }, 4, NULL),
                 KL_CH_VALUES);                                      /* 571 */
        apply(&m, 'T', 'G', (const uint8_t[]){ 0x18, 6, 0x02, 0x16 }, 4, NULL);   /* 534 */
        apply(&m, 'T', 'G', (const uint8_t[]){ 0x18, 5, 0x0A, 0x2B }, 4, NULL);   /* 2603 */
        apply(&m, 'T', 'G', (const uint8_t[]){ 0x18, 18, 0x08, 0x30 }, 4, NULL);  /* 2096 */
        /* a negative evaporation temperature, -1.50, in the board's signed form */
        apply(&m, 'T', 'G', (const uint8_t[]){ 0x18, 8, 0xFF, 0x69 }, 4, NULL);
        CHECK_EQ(apply(&m, 'T', 'G', (const uint8_t[]){ 0x18, 19, 0, 1 }, 4, NULL), 0);
        CHECK_EQ(apply(&m, 'T', 'G', (const uint8_t[]){ 0x17, 1, 0, 1 }, 4, NULL), 0);
        CHECK_EQ(apply(&m, 'T', 'G', (const uint8_t[]){ 0x18, 1, 0 }, 3, NULL), 0);
        sk.n = 0;
        kl_jw_init(&w, buf, sizeof buf, sink_flush, &sk);
        kl_json_state(&w, &m, &b, &x);
        kl_jw_end(&w);
        CHECK(!w.err);
        CHECK_HAS(sk.out, "\"exv_aabning\":26.03,\"overhedning\":5.34,"
                          "\"fordampning_temp\":-1.50,");
        CHECK_HAS(sk.out, "\"kompressor_stroem\":5.71,");
        CHECK_HAS(sk.out, "\"drev_status\":2096");
        CHECK_HAS(sk.out, "\"g18\":[0,0,0,0,0,2603,534,0,65385,0,0,0,0,571,0,0,0,0,2096]");
    }

    /* settings */
    apply(&m, 'T', 'D', (const uint8_t[]){ 1, 0, 1, 0, 2, 0 }, 6, NULL);
    sk.n = 0;
    kl_jw_init(&w, buf, sizeof buf, sink_flush, &sk);
    kl_json_settings(&w, &m, 3000000);
    kl_jw_end(&w);
    CHECK(strncmp(sk.out, "{\"t\":\"settings\",\"settings\":[{\"v\":1,\"min\":0,\"max\":2,"
                          "\"type\":0,\"age_s\":2},null,", 72) == 0);

    /* alarm log */
    apply(&m, 'T', 'L', (const uint8_t[]){ 1, 1, 0, 0x53, 12, 30, 9, 11 }, 8, NULL);
    kl_jw_init(&w, buf, sizeof buf, NULL, NULL);
    kl_json_alarmlog(&w, &m, false);
    kl_jw_end(&w);
    CHECK_STR(buf, "{\"t\":\"alarmlog\",\"fetching\":false,\"complete\":false,"
                   "\"slots\":[null,[0,83,12,30,9,11],null,null,null,null,null,null,null,null]}");

    /* frame for the log */
    kl_jw_init(&w, buf, sizeof buf, NULL, NULL);
    kl_json_frame(&w, 1234567, KL_SRC_ESP, (const uint8_t[]){ 0x42, 0x44, 0xab }, 3, true);
    kl_jw_end(&w);
    CHECK_STR(buf, "{\"t\":\"frame\",\"ms\":1234,\"src\":\"esp\",\"ok\":true,\"hex\":\"4244ab\"}");
}

static void test_logring(void)
{
    static struct kl_logring l;
    uint8_t d[64] = { 1, 2, 3 };

    kl_logring_init(&l);
    CHECK(kl_logring_get(&l, 0) == NULL);
    CHECK(kl_logring_get(&l, 1) == NULL);
    kl_logring_add(&l, KL_SRC_TFT, d, 3, true, 10);
    CHECK(kl_logring_get(&l, 1) != NULL);
    CHECK_EQ(kl_logring_get(&l, 1)->d[2], 3);
    for (unsigned i = 0; i < KL_LOGRING_N + 5; i++) {
        kl_logring_add(&l, KL_SRC_BOARD, d, 64, false, 20 + i);
    }
    CHECK(kl_logring_get(&l, 1) == NULL);
    CHECK_EQ(kl_logring_first(&l), KL_LOGRING_N + 7 - KL_LOGRING_N);
    CHECK_EQ(kl_logring_get(&l, kl_logring_first(&l))->n, 64);
    CHECK(kl_logring_get(&l, l.next_seq) == NULL);
}

static void test_jparse(void)
{
    const char *j = " { \"x\" : {\"i\":1, \"s\":\"}\"} , \"arr\":[1,[2],\"]\"], "
                    "\"i\":13,\"v\" : -55 ,\"f\":1.5, \"on\":true,\"off\":false,"
                    "\"s\":\"a\\\"b\\\\c\"} ";
    long v = 0;
    bool b = false;
    char s[8];

    CHECK(kl_jp_int(j, "i", &v));
    CHECK_EQ(v, 13);
    CHECK(kl_jp_int(j, "v", &v));
    CHECK_EQ(v, -55);
    CHECK(!kl_jp_int(j, "f", &v));       /* not an integer */
    CHECK(!kl_jp_int(j, "missing", &v));
    CHECK(kl_jp_bool(j, "on", &b) && b);
    CHECK(kl_jp_bool(j, "off", &b) && !b);
    CHECK(!kl_jp_bool(j, "i", &b));
    CHECK(kl_jp_str(j, "s", s, sizeof s));
    CHECK_STR(s, "a\"b\\c");
    CHECK(!kl_jp_str(j, "s", s, 5));     /* does not fit */
    CHECK(!kl_jp_int("[1]", "i", &v));
    CHECK(!kl_jp_int("{\"i\":", "i", &v));
    CHECK(!kl_jp_int("{\"a\":\"unterminated", "i", &v));
    CHECK(!kl_jp_int("", "i", &v));
    {
        char u[16];

        /* \u escapes (Python's json.dumps): "æø €" and a surrogate pair */
        CHECK(kl_jp_str("{\"p\":\"\\u00e6\\u00F8 \\u20ac\"}", "p", u, sizeof u));
        CHECK_STR(u, "\xc3\xa6\xc3\xb8 \xe2\x82\xac");
        CHECK(kl_jp_str("{\"p\":\"x\\ud83d\\ude00\"}", "p", u, sizeof u));
        CHECK_STR(u, "x\xf0\x9f\x98\x80");
        CHECK(!kl_jp_str("{\"p\":\"\\ud83d\"}", "p", u, sizeof u));   /* lone half */
        CHECK(!kl_jp_str("{\"p\":\"\\u0000\"}", "p", u, sizeof u));   /* NUL */
        CHECK(!kl_jp_str("{\"p\":\"\\u12g4\"}", "p", u, sizeof u));   /* not hex */
        CHECK(!kl_jp_str("{\"p\":\"\\u20ac\"}", "p", u, 3));          /* does not fit */
    }
}

/* ---- bus against the simulator ---------------------------------------------------- */

static struct sim S;

#define SEC 1000000ull

static void settle_all_settings(struct sim *s)
{
    /* one 'D' 01 per 13-slot round robin of ~110 ms each: 110 settings in ~160 s */
    sim_run(s, 175 * SEC);
}

static void test_passive(void)
{
    sim_init(&S, false);
    sim_run(&S, 10 * SEC);
    CHECK(S.tft.requests > 80);
    CHECK_EQ(S.tft.timeouts, 0);
    CHECK_EQ(S.collisions, 0);
    CHECK_EQ(S.esp_frames, 0);
    CHECK_EQ(S.bus.st.bad_crc, 0);
    CHECK_EQ(S.m.temp[0], 200);
    CHECK_EQ(kl_signed15(S.m.temp[5]), -52);
    CHECK_EQ(S.m.refrig[5], 4140);
    CHECK_EQ(S.m.op_status, 3);
    CHECK(kl_alarm_active(&S.m, 3));
    CHECK_EQ(S.m.status10[1], 352);
    CHECK(S.m.seen_us[KL_G_TFTTIME] != 0);
    /* the TFT's round robin is undisturbed: ~120 ms per request (docs §6.2) */
    CHECK(S.tft.requests >= 85 && S.tft.requests <= 95);
}

static void test_write_bypass(void)
{
    int32_t id;

    sim_init(&S, false);
    /* refused before the limits are known */
    CHECK_EQ(kl_bus_submit(&S.bus, KL_JOB_WRITE, 13, 55), KL_E_UNKNOWN);
    settle_all_settings(&S);
    CHECK(S.m.set[13].seen_us != 0);
    CHECK_EQ(S.m.set[13].max, 80);
    CHECK_EQ(kl_bus_submit(&S.bus, KL_JOB_WRITE, 13, 81), KL_E_RANGE);
    CHECK_EQ(kl_bus_submit(&S.bus, KL_JOB_WRITE, 13, 24), KL_E_RANGE);
    CHECK_EQ(kl_bus_submit(&S.bus, KL_JOB_WRITE, 30, 1), KL_E_U16);
    CHECK_EQ(kl_bus_submit(&S.bus, KL_JOB_WRITE, 31, 1), KL_E_U16);
    CHECK_EQ(kl_bus_submit(&S.bus, KL_JOB_WRITE, 110, 1), KL_E_ARG);

    id = kl_bus_submit(&S.bus, KL_JOB_WRITE, 13, 55);
    CHECK(id > 0);
    CHECK(sim_run_job(&S, (uint32_t)id, 2 * SEC));
    CHECK_EQ(S.last_job_result, KL_JR_OK);
    CHECK_EQ(S.board.set[13].v, 55);
    CHECK_EQ(S.board.writes, 1);
    CHECK_EQ(S.m.set[13].v, 55);
    CHECK_EQ(S.esp_frames, 1);
    sim_run(&S, 2 * SEC);
    CHECK_EQ(S.collisions, 0);
    CHECK_EQ(S.tft.timeouts, 0);
    /* in bypass the TFT also sees the echo and takes the new value */
    CHECK_EQ(S.tft.foreign, 1);
    CHECK_EQ(S.tft.set_v[13], 55);
}

static void test_read_all_bypass(void)
{
    int32_t id;

    /* the board answers our frames after SIM_ESP_REPLY_US (45 ms): every read must
     * succeed on its first try, one frame per setting, without disturbing the TFT */
    sim_init(&S, false);
    sim_run(&S, 1 * SEC);
    id = kl_bus_submit(&S.bus, KL_JOB_READ_ALL, 0, 0);
    CHECK(id > 0);
    CHECK(sim_run_job(&S, (uint32_t)id, 60 * SEC));
    CHECK_EQ(S.last_job_result, KL_JR_OK);
    CHECK_EQ(S.esp_frames, KL_SETTINGS);
    CHECK_EQ(S.bus.st.timeouts, 0);
    CHECK_EQ(S.bus.st.replies, KL_SETTINGS);
    CHECK_EQ(S.collisions, 0);
    CHECK_EQ(S.tft.timeouts, 0);
    CHECK(S.m.set[109].seen_us != 0);
}

static void test_calendar(void)
{
    int32_t id;
    uint32_t f0;

    sim_init(&S, false);
    for (unsigned i = 0; i < KL_CALENDARS; i++) {
        S.tft.cal[i] = S.board.calendar[i]; /* as after the TFT's start-up read */
    }
    sim_run(&S, 1 * SEC);

    CHECK_EQ(kl_bus_submit_cal(&S.bus, KL_CALENDARS, 0), KL_E_ARG);
    CHECK_EQ(kl_bus_submit_cal(&S.bus, 0, 0x01000000u), KL_E_ARG); /* hour 24 */
    CHECK_EQ(kl_bus_submit(&S.bus, KL_JOB_CAL_WRITE, 0, 0), KL_E_ARG);

    /* calendar 2 ("stop hot water"), day 3 = index 9: hours 0-3 and 20-23 */
    id = kl_bus_submit_cal(&S.bus, 9, 0x00F0000Fu);
    CHECK(id > 0);
    CHECK(sim_run_job(&S, (uint32_t)id, 3 * SEC));
    CHECK_EQ(S.last_job_result, KL_JR_OK);
    CHECK_EQ(S.last_job_value, 0x00F0000F);
    CHECK_EQ(S.board.calendar[9], 0x00F0000Fu);
    CHECK_EQ(S.board.cal_writes, 1);
    CHECK_EQ(S.board.calendar[0], 0x00FF00FFu);   /* nothing else on the board */
    CHECK_EQ(S.m.calendar[9], 0x00F0000Fu);
    CHECK_EQ(S.esp_frames, 2);                     /* 'D' 65, then 'D' 64 */
    CHECK_EQ(S.bus.st.timeouts, 0);
    sim_run(&S, 1 * SEC);
    CHECK_EQ(S.collisions, 0);
    CHECK_EQ(S.tft.timeouts, 0);
    /* the TFT saw our 'D' 65 reply: its handler copied its own edit buffer into its
     * copy of calendar 1 day 1; the read-back put the right value into day 9 */
    CHECK_EQ(S.tft.cal65, 1);
    CHECK_EQ(S.tft.cal[9], 0x00F0000Fu);
    CHECK_EQ(S.tft.cal[0], 0);

    /* the read-back finds another value: mismatch, with what the board reported */
    S.board.cal_no_data = true;
    id = kl_bus_submit_cal(&S.bus, 10, 0x1u);
    CHECK(sim_run_job(&S, (uint32_t)id, 3 * SEC));
    CHECK_EQ(S.last_job_result, KL_JR_MISMATCH);
    CHECK_EQ(S.last_job_value, -1);
    S.board.cal_no_data = false;

    /* re-read all three calendars, one day per quiet window */
    for (unsigned i = 0; i < KL_CALENDARS; i++) {
        S.board.calendar[i] = 0x10000u * i + i;
    }
    f0 = S.esp_frames;
    id = kl_bus_submit(&S.bus, KL_JOB_CAL_READ, 0, 0);
    CHECK(id > 0);
    CHECK(sim_run_job(&S, (uint32_t)id, 10 * SEC));
    CHECK_EQ(S.last_job_result, KL_JR_OK);
    CHECK_EQ(S.esp_frames - f0, KL_CALENDARS);
    for (unsigned i = 0; i < KL_CALENDARS; i++) {
        CHECK_EQ(S.m.calendar[i], 0x10000u * i + i);
        CHECK_EQ(S.tft.cal[i], 0x10000u * i + i); /* the TFT stores every 'D' 64 */
    }
    CHECK_EQ(S.bus.st.timeouts, 0);
    CHECK_EQ(S.collisions, 0);
    CHECK_EQ(S.tft.timeouts, 0);

    /* bridge mode: our replies stay away from the TFT */
    kl_bus_set_mode(&S.bus, KL_MODE_BRIDGE);
    sim_run(&S, 1 * SEC);
    CHECK_EQ(S.bus.mode, KL_MODE_BRIDGE);
    f0 = S.tft.cal65;
    id = kl_bus_submit_cal(&S.bus, 20, 0x00800001u);
    CHECK(sim_run_job(&S, (uint32_t)id, 3 * SEC));
    CHECK_EQ(S.last_job_result, KL_JR_OK);
    CHECK_EQ(S.board.calendar[20], 0x00800001u);
    CHECK_EQ(S.tft.cal65, f0);
    sim_run(&S, 2 * SEC);
    CHECK_EQ(S.tft.timeouts, 0);
}

static void test_g18(void)
{
    int32_t id;

    /* the bridge reads the 19 read-outs itself, one per quiet window */
    sim_init(&S, false);
    sim_run(&S, 1 * SEC);
    kl_bus_set_mode(&S.bus, KL_MODE_BRIDGE);
    sim_run(&S, 500000);
    CHECK(S.bridge_relays);
    CHECK(!kl_bus_has_job(&S.bus, KL_JOB_G18_READ));
    id = kl_bus_submit(&S.bus, KL_JOB_G18_READ, 0, 0);
    CHECK(id > 0);
    CHECK(kl_bus_has_job(&S.bus, KL_JOB_G18_READ));
    CHECK(sim_run_job(&S, (uint32_t)id, 10 * SEC));
    CHECK_EQ(S.last_job_result, KL_JR_OK);
    CHECK_EQ(S.last_job_value, KL_G18);
    CHECK(!kl_bus_has_job(&S.bus, KL_JOB_G18_READ));
    CHECK_EQ(S.esp_frames, KL_G18);
    CHECK_EQ(memcmp(S.m.g18, S.board.g18, sizeof S.m.g18), 0);
    CHECK_EQ(S.bus.st.timeouts, 0);
    sim_run(&S, 1 * SEC);
    CHECK_EQ(S.collisions, 0);
    CHECK_EQ(S.tft.timeouts, 0);
    /* a write queued during the read goes out before the read is done */
    settle_all_settings(&S);
    id = kl_bus_submit(&S.bus, KL_JOB_G18_READ, 0, 0);
    sim_run(&S, 400000);                       /* a few read-outs in */
    {
        int32_t wid = kl_bus_submit(&S.bus, KL_JOB_WRITE, 13, 60);

        CHECK(sim_run_job(&S, (uint32_t)wid, 1 * SEC));
        CHECK_EQ(S.last_job_result, KL_JR_OK);
        CHECK_EQ(S.board.set[13].v, 60);
        CHECK(kl_bus_has_job(&S.bus, KL_JOB_G18_READ)); /* still reading */
    }
    CHECK(sim_run_job(&S, (uint32_t)id, 10 * SEC));
    CHECK_EQ(S.last_job_result, KL_JR_OK);
    CHECK_EQ(S.bus.st.timeouts, 0);

    /* the board is silent in streaks: the read still completes, nothing collides.
     * A register that does not answer is skipped for this cycle (one window, no
     * in-cycle retry) and fetched by the next poll: no 8x hammering, no abort. */
    S.board.g18_busy = true;
    memset(S.m.g18, 0, sizeof S.m.g18);
    S.bus.st.timeouts = 0;
    S.collisions = 0;
    S.board.g18_requests = 0;
    id = kl_bus_submit(&S.bus, KL_JOB_G18_READ, 0, 0);
    CHECK(sim_run_job(&S, (uint32_t)id, 20 * SEC));
    /* the finish result only reflects the last step; skipped steps show in
     * st.timeouts (one per silent register) */
    CHECK(S.bus.st.timeouts > 0);
    CHECK(S.bus.st.timeouts <= KL_G18);           /* at most one try per step */
    CHECK_EQ(S.bus.st.late, 0);                   /* never answered: lost, not late */
    CHECK(S.board.g18_requests <= 2 * KL_G18);
    sim_run(&S, 1 * SEC);
    CHECK_EQ(S.collisions, 0);
    CHECK_EQ(S.tft.timeouts, 0);
    /* the next poll cycle, board no longer silent, fetches every register */
    S.board.g18_busy = false;
    S.bus.st.timeouts = 0;
    id = kl_bus_submit(&S.bus, KL_JOB_G18_READ, 0, 0);
    CHECK(sim_run_job(&S, (uint32_t)id, 20 * SEC));
    CHECK_EQ(S.last_job_result, KL_JR_OK);
    CHECK_EQ(memcmp(S.m.g18, S.board.g18, sizeof S.m.g18), 0);
    CHECK_EQ(S.bus.st.timeouts, 0);
}

/* the board answers every 'G' 18 late (130 ms, past the old 100 ms deadline):
 * with the deadline covering the documented reply tail nothing times out */
static void test_g18_bridge_late(void)
{
    int32_t id;

    sim_init(&S, false);
    sim_run(&S, 1 * SEC);
    kl_bus_set_mode(&S.bus, KL_MODE_BRIDGE);
    sim_run(&S, 500000);
    S.board.g18_late_every = 1;
    id = kl_bus_submit(&S.bus, KL_JOB_G18_READ, 0, 0);
    CHECK(sim_run_job(&S, (uint32_t)id, 20 * SEC));
    CHECK_EQ(S.last_job_result, KL_JR_OK);
    CHECK_EQ(S.bus.st.timeouts, 0);
    CHECK_EQ(memcmp(S.m.g18, S.board.g18, sizeof S.m.g18), 0);
    sim_run(&S, 1 * SEC);
    CHECK_EQ(S.collisions, 0);
    CHECK_EQ(S.tft.timeouts, 0);
}

/* the board answers after 190 ms, past our deadline, and drops a request that
 * arrives meanwhile (measured on the PCB, 2026-12-10: after a late reply the next
 * request was lost 19 of 27 times). Spacing our requests lets the late reply land
 * first: nothing is dropped and one read cycle gets every value. */
static void test_g18_spacing(void)
{
    int32_t id;

    sim_init(&S, false);
    sim_run(&S, 1 * SEC);
    kl_bus_set_mode(&S.bus, KL_MODE_BRIDGE);
    sim_run(&S, 500000);
    S.board.g18_latency_us = 190000;
    memset(S.m.g18, 0, sizeof S.m.g18);
    id = kl_bus_submit(&S.bus, KL_JOB_G18_READ, 0, 0);
    CHECK(sim_run_job(&S, (uint32_t)id, 20 * SEC));
    sim_run(&S, 1 * SEC);                       /* the last late reply */
    CHECK_EQ(S.board.g18_dropped, 0);
    CHECK_EQ(S.esp_frames, KL_G18);
    CHECK_EQ(S.bus.st.timeouts, KL_G18);
    CHECK_EQ(S.bus.st.late, KL_G18);            /* all answered after the deadline */
    CHECK_EQ(memcmp(S.m.g18, S.board.g18, sizeof S.m.g18), 0);
    CHECK_EQ(S.tft.foreign, 0);
    CHECK_EQ(S.tft.timeouts, 0);
    CHECK_EQ(S.collisions, 0);

    /* a write queued while the read waits between two requests still goes out */
    S.board.g18_latency_us = 0;
    settle_all_settings(&S);
    id = kl_bus_submit(&S.bus, KL_JOB_G18_READ, 0, 0);
    sim_run(&S, 600000);
    {
        int32_t wid = kl_bus_submit(&S.bus, KL_JOB_WRITE, 13, 60);

        CHECK(sim_run_job(&S, (uint32_t)wid, 1 * SEC));
        CHECK_EQ(S.last_job_result, KL_JR_OK);
    }
    CHECK(sim_run_job(&S, (uint32_t)id, 20 * SEC));
    CHECK_EQ(S.last_job_result, KL_JR_OK);
}

/* a fake time source: synced, returning a fixed instant */
static bool fake_time_ok(void *ctx, struct kl_time *out) {
    (void)ctx;
    *out = (struct kl_time){ 0, 56, 34, 12, 5, 3, 27, 3 };  /* 2027-03-05 12:34:56 Thu */
    return true;
}

/* a synced source only 24 s from the sim's payload time, same date */
static bool fake_time_close(void *ctx, struct kl_time *out) {
    (void)ctx;
    *out = (struct kl_time){ 0, 20, 4, 3, 9, 11, 26, 1 };   /* 03:04:20 vs 03:04:56... see payload */
    return true;
}

/* never synced: everything passes through */
static bool fake_time_unsynced(void *ctx, struct kl_time *out) {
    (void)ctx; (void)out;
    return false;
}

/* the bridge feeds the board its own time: in bridge mode the time bytes of
 * every forwarded 'X' frame are rewritten from the time source, unless the
 * display is already within 30 s or the source is unsynced */
static void test_x_time_rewrite(void)
{
    static const uint8_t sim_payload[8] = { 1, 5, 4, 3, 9, 11, 26, 1 };

    sim_init(&S, false);
    sim_run(&S, 1 * SEC);
    kl_bus_set_mode(&S.bus, KL_MODE_BRIDGE);
    sim_run(&S, 500000);
    CHECK(S.bridge_relays);

    /* a synced source far from the sim payload: every forwarded 'X' carries
     * the fake time; the display's flag byte passes through untouched */
    kl_bus_set_time_source(&S.bus, fake_time_ok, NULL);
    S.board.last_x_len = 0;
    S.bus.st.time_rewrites = 0;
    sim_run(&S, 3 * SEC);
    CHECK_EQ(S.board.last_x_len, 8);
    CHECK_EQ(memcmp(S.board.last_x + 1, (const uint8_t[]){ 56, 34, 12, 5, 3, 27, 3 }, 7), 0);
    CHECK_EQ(S.board.last_x[0], 1);            /* the display's own flag */
    CHECK(S.bus.st.time_rewrites > 0);

    /* the display within 30 s of our time: pass through byte-identical */
    kl_bus_set_time_source(&S.bus, fake_time_close, NULL);
    S.board.last_x_len = 0;
    S.bus.st.time_rewrites = 0;
    sim_run(&S, 3 * SEC);
    CHECK_EQ(S.bus.st.time_rewrites, 0);
    CHECK_EQ(S.board.last_x_len, 8);
    CHECK_EQ(memcmp(S.board.last_x, sim_payload, 8), 0);

    /* an unsynced source: pass through byte-identical */
    kl_bus_set_time_source(&S.bus, fake_time_unsynced, NULL);
    S.board.last_x_len = 0;
    S.bus.st.time_rewrites = 0;
    sim_run(&S, 3 * SEC);
    CHECK_EQ(S.bus.st.time_rewrites, 0);
    CHECK_EQ(S.board.last_x_len, 8);
    CHECK_EQ(memcmp(S.board.last_x, sim_payload, 8), 0);
    sim_run(&S, 1 * SEC);
    CHECK_EQ(S.collisions, 0);
    CHECK_EQ(S.tft.timeouts, 0);
}

static void test_g18_bypass(void)
{
    int32_t id;

    /* docs §5 'G': a second master must not send 'G' 18 in bypass — the board's
     * reply comes 56-96 ms late or ~120 ms after the TFT's next request, where
     * it corrupted the TFT's ACK (2026-11-14). The shared wire would carry it. */
    sim_init(&S, false);
    sim_run(&S, 1 * SEC);
    id = kl_bus_submit(&S.bus, KL_JOB_G18_READ, 0, 0);
    CHECK(id > 0);
    CHECK(sim_run_job(&S, (uint32_t)id, 1 * SEC));
    CHECK_EQ(S.last_job_result, KL_JR_INVALID);
    CHECK_EQ(S.esp_frames, 0);          /* nothing went out */
    CHECK_EQ(S.bus.st.timeouts, 0);     /* and no retries */
    sim_run(&S, 1 * SEC);
    CHECK_EQ(S.collisions, 0);
    /* queued in bypass but the relays close before it can send: it runs there */
    id = kl_bus_submit(&S.bus, KL_JOB_G18_READ, 0, 0);
    CHECK(id > 0);
    kl_bus_set_mode(&S.bus, KL_MODE_BRIDGE);
    CHECK(sim_run_job(&S, (uint32_t)id, 15 * SEC));
    CHECK_EQ(S.last_job_result, KL_JR_OK);
    CHECK_EQ(S.esp_frames, KL_G18);
    CHECK_EQ(memcmp(S.m.g18, S.board.g18, sizeof S.m.g18), 0);
    sim_run(&S, 1 * SEC);
    CHECK_EQ(S.collisions, 0);
    CHECK_EQ(S.tft.timeouts, 0);
}

static void test_g18_late(void)
{
    int32_t id;

    /* the board sometimes answers ~120-130 ms late (docs §5 'G', 2026-11-14);
     * the 150 ms deadline (KL_REPLY_G18_US) accepts it, so nothing times out —
     * the reply must reach the model but never the TFT segment: forwarded late
     * replies collided with the TFT's ACK. */
    sim_init(&S, false);
    S.board.g18_late_every = 4;     /* every 4th 'G' 18 request answered ~120 ms late */
    kl_bus_set_mode(&S.bus, KL_MODE_BRIDGE);
    sim_run(&S, 500000);
    CHECK(S.bridge_relays);
    id = kl_bus_submit(&S.bus, KL_JOB_G18_READ, 0, 0);
    CHECK(sim_run_job(&S, (uint32_t)id, 30 * SEC));
    CHECK_EQ(S.last_job_result, KL_JR_OK);
    CHECK_EQ(S.bus.st.timeouts, 0); /* the deadline covers the late replies */
    CHECK_EQ(memcmp(S.m.g18, S.board.g18, sizeof S.m.g18), 0);
    CHECK_EQ(S.tft.foreign, 0);     /* no 'G' 18 reply reached the TFT */
    sim_run(&S, 2 * SEC);           /* ...not even after the read finished */
    CHECK_EQ(S.tft.foreign, 0);
    CHECK_EQ(S.tft.timeouts, 0);
    CHECK_EQ(S.collisions, 0);
}

static void test_g18_bypass_switch(void)
{
    int32_t id;
    uint64_t t0;

    /* the relays must not open while the board may still answer our last 'G' 18
     * request (~120 ms late): the switch to bypass waits out the quiet time, and
     * the queued read then finishes without transmitting. */
    sim_init(&S, false);
    S.board.g18_late_every = 1;     /* every 'G' 18 request answered ~120 ms late */
    kl_bus_set_mode(&S.bus, KL_MODE_BRIDGE);
    sim_run(&S, 500000);
    CHECK(S.bridge_relays);
    id = kl_bus_submit(&S.bus, KL_JOB_G18_READ, 0, 0);
    /* run until one of our requests is out with its late reply pending, then ask
     * for bypass at once */
    t0 = S.esp_sent_at;
    do {
        sim_run(&S, SIM_STEP_US);
    } while (S.esp_sent_at == t0 || !S.g18_reply_n);
    kl_bus_set_mode(&S.bus, KL_MODE_BYPASS);
    CHECK(S.bridge_relays);                    /* still in bridge mode */
    sim_run(&S, 100000);                       /* 100 ms: inside the quiet time */
    CHECK(S.bridge_relays);
    CHECK_EQ(S.tft.foreign, 0);                /* and the late reply stayed ours */
    /* past the quiet time the relays open at the next quiet window: the TFT's
     * bulk 's' reads can delay that, so wait for the open instead of a fixed
     * 150 ms (the switch must still complete well inside a second) */
    {
        uint64_t t_end = S.now + 2 * SEC;

        while (S.bridge_relays && S.now < t_end) {
            sim_run(&S, SIM_STEP_US);
        }
    }
    CHECK(!S.bridge_relays);
    CHECK_EQ(S.bus.mode, KL_MODE_BYPASS);
    CHECK_EQ(S.tft.foreign, 0);  /* the late reply was held back, not put on the wire */
    CHECK(sim_run_job(&S, (uint32_t)id, 1 * SEC));
    CHECK_EQ(S.last_job_result, KL_JR_INVALID);/* never sent in bypass */
    sim_run(&S, 1 * SEC);
    CHECK_EQ(S.tft.timeouts, 0);
}

static void test_jobs_bypass(void)
{
    int32_t id;
    uint32_t before;

    sim_init(&S, false);
    sim_run(&S, 3 * SEC);

    id = kl_bus_submit(&S.bus, KL_JOB_RESET_ALARM, 3, 0);
    CHECK(sim_run_job(&S, (uint32_t)id, 2 * SEC));
    CHECK_EQ(S.last_job_result, KL_JR_OK);
    id = kl_bus_submit(&S.bus, KL_JOB_RESET_ALARM, 3, 0);
    CHECK(sim_run_job(&S, (uint32_t)id, 2 * SEC));
    CHECK_EQ(S.last_job_result, KL_JR_REFUSED);
    sim_run(&S, 10 * SEC); /* 'O' 00 1 comes every 6th round robin, ~9.4 s */
    CHECK(!kl_alarm_active(&S.m, 3));

    id = kl_bus_submit(&S.bus, KL_JOB_LOG, 0, 0);
    CHECK(sim_run_job(&S, (uint32_t)id, 5 * SEC));
    CHECK_EQ(S.last_job_result, KL_JR_OK);
    CHECK_EQ(S.m.log_seen, 0x3FF);
    CHECK_EQ(S.m.log[7].code, 0x57);
    CHECK_EQ(S.m.log[4].marker, 0);

    /* 'L' 03: the board answers; the log reads back empty */
    id = kl_bus_submit(&S.bus, KL_JOB_CLEAR_LOG, 0, 0);
    CHECK(sim_run_job(&S, (uint32_t)id, 2 * SEC));
    CHECK_EQ(S.last_job_result, KL_JR_OK);
    id = kl_bus_submit(&S.bus, KL_JOB_LOG, 0, 0);
    CHECK(sim_run_job(&S, (uint32_t)id, 5 * SEC));
    for (unsigned i = 0; i < KL_LOG; i++) {
        if (S.m.log_seen & (1u << i)) {
            CHECK_EQ(S.m.log[i].code, 0);
        }
    }

    /* 'F' 04 has no reply in the spec: sent once, never retried */
    before = S.esp_frames;
    id = kl_bus_submit(&S.bus, KL_JOB_RESET_MSGS, 0, 0);
    CHECK(sim_run_job(&S, (uint32_t)id, 2 * SEC));
    CHECK_EQ(S.last_job_result, KL_JR_NO_REPLY);
    CHECK_EQ(S.esp_frames - before, 1);

    /* a full queue: one frame per TFT cycle, the TFT keeps polling */
    for (unsigned i = 0; i < KL_QUEUE; i++) {
        CHECK(kl_bus_submit(&S.bus, KL_JOB_READ, (uint8_t)i, 0) > 0);
    }
    CHECK_EQ(kl_bus_submit(&S.bus, KL_JOB_READ, 0, 0), KL_E_FULL);
    before = S.tft.requests;
    sim_run(&S, 5 * SEC);
    CHECK_EQ(kl_bus_queued(&S.bus), 0);
    CHECK(S.tft.requests - before >= 20);
    CHECK_EQ(S.collisions, 0);
    CHECK_EQ(S.tft.timeouts, 0);
    CHECK_EQ(S.bus.st.timeouts, 0);

    /* read-all yields to a write queued behind it */
    {
        int32_t all = kl_bus_submit(&S.bus, KL_JOB_READ_ALL, 0, 0), w;
        sim_run(&S, SEC);
        w = kl_bus_submit(&S.bus, KL_JOB_WRITE, 13, 33);
        CHECK(sim_run_job(&S, (uint32_t)w, SEC));
        CHECK_EQ(S.last_job_result, KL_JR_OK);
        CHECK(sim_run_job(&S, (uint32_t)all, 40 * SEC));
        CHECK_EQ(S.last_job_value, KL_SETTINGS);
        CHECK_EQ(S.m.set[109].v, S.board.set[109].v);
        CHECK_EQ(S.collisions, 0);
        CHECK_EQ(S.tft.timeouts, 0);
    }
}

static void test_bulk_read(void)
{
    int32_t id;

    /* the TFT's start-up bulk read: no quiet window, nothing may be sent */
    sim_init(&S, true);
    sim_run(&S, 200000);
    CHECK(S.tft.bulk);
    sim_run(&S, 6 * SEC);
    CHECK(!S.tft.bulk);
    /* every setting with its limits came in through 's' */
    CHECK_EQ(S.m.set[13].max, 80);
    CHECK_STR(S.m.str9, "SERIAL123");

    sim_init(&S, true);
    sim_run(&S, 100000);
    /* the limits are not known yet, so use a read */
    id = kl_bus_submit(&S.bus, KL_JOB_READ, 13, 0);
    CHECK(sim_run_job(&S, (uint32_t)id, 10 * SEC));
    CHECK_EQ(S.last_job_result, KL_JR_OK);
    CHECK_EQ(S.esp_frames_in_bulk, 0);
    CHECK_EQ(S.collisions, 0);
    CHECK_EQ(S.tft.timeouts, 0);
}

static void test_bridge(void)
{
    int32_t id;
    uint32_t r0;

    sim_init(&S, false);
    settle_all_settings(&S);
    kl_bus_set_mode(&S.bus, KL_MODE_BRIDGE);
    sim_run(&S, 500000);
    CHECK(S.bridge_relays);
    CHECK_EQ(S.bus.mode, KL_MODE_BRIDGE);
    CHECK_EQ(S.last_mode, KL_MODE_BRIDGE);

    r0 = S.tft.replies;
    sim_run(&S, 10 * SEC);
    CHECK(S.tft.replies - r0 > 80);       /* replies are forwarded to the TFT */
    CHECK_EQ(S.tft.timeouts, 0);
    CHECK(S.bus.st.forwarded > 160);

    id = kl_bus_submit(&S.bus, KL_JOB_WRITE, 13, 70);
    CHECK(sim_run_job(&S, (uint32_t)id, 2 * SEC));
    CHECK_EQ(S.last_job_result, KL_JR_OK);
    CHECK_EQ(S.board.set[13].v, 70);
    id = kl_bus_submit(&S.bus, KL_JOB_LOG, 0, 0);
    CHECK(sim_run_job(&S, (uint32_t)id, 5 * SEC));
    CHECK_EQ(S.last_job_result, KL_JR_OK);
    sim_run(&S, 2 * SEC);
    CHECK_EQ(S.tft.foreign, 0);           /* our replies were not passed on */
    CHECK_EQ(S.tft.timeouts, 0);
    CHECK_EQ(S.collisions, 0);
    /* the TFT still learns the new value through its own 'D' 01 later */

    /* back to bypass on request */
    kl_bus_set_mode(&S.bus, KL_MODE_BYPASS);
    sim_run(&S, 500000);
    CHECK(!S.bridge_relays);
    sim_run(&S, 3 * SEC);
    CHECK_EQ(S.tft.timeouts, 0);
}

static void test_failsafe(void)
{
    sim_init(&S, false);
    sim_run(&S, SEC);
    kl_bus_set_mode(&S.bus, KL_MODE_BRIDGE);
    sim_run(&S, SEC);
    CHECK(S.bridge_relays);
    S.board.mute = true;
    sim_run(&S, 2 * SEC);
    CHECK(!S.bridge_relays);
    CHECK_EQ(S.bus.mode, KL_MODE_BYPASS);
    CHECK_EQ(S.bus.st.failsafe, 1);
    S.board.mute = false;
    sim_run(&S, 200000); /* the TFT's request sent while muted times out first */
    {
        uint32_t t0 = S.tft.timeouts;
        sim_run(&S, 3 * SEC);
        CHECK_EQ(S.tft.timeouts, t0);   /* the bus works again straight through */
    }
}

int main(void)
{
    test_frame();
    test_model();
    test_json();
    test_logring();
    test_jparse();
    test_passive();
    test_write_bypass();
    test_read_all_bypass();
    test_calendar();
    test_g18();
    test_g18_bridge_late();
    test_g18_spacing();
    test_x_time_rewrite();
    test_g18_bypass();
    test_g18_late();
    test_g18_bypass_switch();
    test_jobs_bypass();
    test_bulk_read();
    test_bridge();
    test_failsafe();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
