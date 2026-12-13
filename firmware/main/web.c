/* HTTP server: the page, the two name tables and the JSON API (API.md).
 *
 * The bus may never wait on the network: responses are built into static buffers with
 * the app lock held and sent with the lock released.
 * esp_http_server serves requests from one task; WebSocket pushes run in their own
 * task ("ws") and only ever use httpd_ws_send_frame_async. */
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_wifi.h"

#include "app.h"
#include "auth.h"
#include "kl_jparse.h"
#include "ota.h"
#include "web.h"
#include "wifi.h"

static const char *TAG = "http";

extern const uint8_t index_html_start[] asm("_binary_index_html_start");
extern const uint8_t index_html_end[] asm("_binary_index_html_end");
extern const uint8_t settings_csv_start[] asm("_binary_settings_csv_start");
extern const uint8_t settings_csv_end[] asm("_binary_settings_csv_end");
extern const uint8_t alarm_csv_start[] asm("_binary_alarm_codes_csv_start");
extern const uint8_t alarm_csv_end[] asm("_binary_alarm_codes_csv_end");

/* Sized for the fully-populated end state: /api/state with all raw arrays and ages
 * ~5.5 KB, 110 settings ~6.5 KB, a log batch of 24 frames ~4.5 KB. */
#define STATE_BUF   7168u
#define OTHER_BUF   8192u
#define LOG_BUF     8192u
#define WS_CLIENTS  8u
#define WS_RX_CAP   128u /* our messages are {"log":true} */

struct ws_client {
    int fd;
    bool log;            /* wants bus frames streamed */
    bool want_state;     /* send a full state on the next push tick */
    bool stale;          /* a send failed or the socket errored; sweep */
    uint32_t last_seq;   /* no frame rows pushed beyond this */
    int64_t last_state_us;
    uint32_t last_results;
};

static httpd_handle_t httpd;
static struct ws_client ws[WS_CLIENTS];
static volatile bool restart_pending; /* after a /api/wifi save or /api/ota; see request_restart */
static int64_t restart_at;
static char b_state[STATE_BUF], b_other[OTHER_BUF], b_log[LOG_BUF],
            b_push[STATE_BUF], ws_rx[WS_RX_CAP];

/* Ask the ws task to restart the ESP ~1 s from now (after the answer went out). */
static void request_restart(void)
{
    restart_at = esp_timer_get_time();
    restart_pending = true;
}

/* ---- builders: called with the app lock held, return the length, 0 = overflow ---- */

static size_t build_state(char *buf, size_t cap)
{
    struct kl_ext x;
    struct kl_jw w;

    app_fill_ext(&x);
    kl_jw_init(&w, buf, cap, NULL, NULL);
    kl_json_state(&w, &app.m, &app.bus, &x);
    return kl_jw_end(&w);
}

static size_t build_settings(char *buf, size_t cap)
{
    struct kl_jw w;

    kl_jw_init(&w, buf, cap, NULL, NULL);
    kl_json_settings(&w, &app.m, (uint64_t)esp_timer_get_time());
    return kl_jw_end(&w);
}

static size_t build_alarmlog(char *buf, size_t cap)
{
    struct kl_jw w;
    bool fetching = false;

    if (app.bus.q_len) {
        uint8_t t = app.bus.q[0].type;

        fetching = t == KL_JOB_LOG || t == KL_JOB_CLEAR_LOG;
    }
    kl_jw_init(&w, buf, cap, NULL, NULL);
    kl_json_alarmlog(&w, &app.m, fetching);
    return kl_jw_end(&w);
}

/* The APP_RESULTS newest finished jobs, newest first. */
static size_t build_jobs(char *buf, size_t cap)
{
    struct kl_jw w;
    uint64_t now = (uint64_t)esp_timer_get_time();

    kl_jw_init(&w, buf, cap, NULL, NULL);
    kl_jw_obj(&w, NULL);
    kl_jw_str(&w, "t", "jobs");
    kl_jw_arr(&w, "jobs");
    for (int k = (int)app.n_results - 1;
         k >= 0 && k >= (int)app.n_results - (int)APP_RESULTS; k--) {
        const struct app_result *j = &app.results[k % APP_RESULTS];

        kl_jw_obj(&w, NULL);
        kl_jw_uint(&w, "id", j->id);
        kl_jw_str(&w, "type", kl_job_type_name((enum kl_job_type)j->type));
        kl_jw_uint(&w, "i", j->a);
        kl_jw_uint(&w, "v", j->v);
        kl_jw_str(&w, "res", kl_job_result_name((enum kl_job_result)j->result));
        kl_jw_int(&w, "value", j->value);
        kl_jw_uint(&w, "ago_ms", (unsigned long)((now - j->t_us) / 1000u));
        kl_jw_obj_end(&w);
    }
    kl_jw_arr_end(&w);
    kl_jw_obj_end(&w);
    return kl_jw_end(&w);
}

/* ---- helpers ------------------------------------------------------------------ */

/* Builds a (small) response under the lock and sends it with the lock released. */
#define BUILT(fname, obuf, build)                                             \
    static esp_err_t fname(httpd_req_t *r)                                    \
    {                                                                         \
        size_t n;                                                             \
        app_lock();                                                           \
        n = build(obuf, sizeof obuf);                                         \
        app_unlock();                                                         \
        if (!n) {                                                             \
            /* buffer too small: answer an error and stay alive */            \
            httpd_resp_send_err(r, HTTPD_500_INTERNAL_SERVER_ERROR, "overflow");\
            return ESP_OK;                                                    \
        }                                                                     \
        return json_plain(r, obuf, n);                                        \
    }

static esp_err_t json_plain(httpd_req_t *r, const char *buf, size_t n)
{
    httpd_resp_set_type(r, HTTPD_TYPE_JSON);
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    return httpd_resp_send(r, buf, (ssize_t)n);
}

static esp_err_t read_body(httpd_req_t *r, char *buf, size_t cap)
{
    long n = (long)r->content_len;
    int got = 0;

    if (n <= 0 || n >= (long)cap) {
        return ESP_FAIL; /* no body or too large */
    }
    while (got < n) {
        int k = httpd_req_recv(r, buf + got, (size_t)(n - got));

        if (k <= 0) {
            return ESP_FAIL;
        }
        got += k;
    }
    buf[got] = '\0';
    return ESP_OK;
}

static esp_err_t respond_err(httpd_req_t *r, const char *what)
{
    char buf[64];
    struct kl_jw w;
    size_t n;

    kl_jw_init(&w, buf, sizeof buf, NULL, NULL);
    kl_jw_obj(&w, NULL);
    kl_jw_bool(&w, "ok", false);
    kl_jw_str(&w, "err", what);
    kl_jw_obj_end(&w);
    n = kl_jw_end(&w);
    return json_plain(r, buf, n);
}

static esp_err_t respond_ok_id(httpd_req_t *r, int32_t id)
{
    char buf[32];
    struct kl_jw w;
    size_t n;

    kl_jw_init(&w, buf, sizeof buf, NULL, NULL);
    kl_jw_obj(&w, NULL);
    kl_jw_bool(&w, "ok", true);
    if (id) {
        kl_jw_int(&w, "id", id);
    }
    kl_jw_obj_end(&w);
    n = kl_jw_end(&w);
    return json_plain(r, buf, n);
}

static esp_err_t respond_ok_version(httpd_req_t *r, const char *version)
{
    char buf[96];
    struct kl_jw w;
    size_t n;

    kl_jw_init(&w, buf, sizeof buf, NULL, NULL);
    kl_jw_obj(&w, NULL);
    kl_jw_bool(&w, "ok", true);
    kl_jw_str(&w, "version", version);
    kl_jw_obj_end(&w);
    n = kl_jw_end(&w);
    return json_plain(r, buf, n);
}

/* One record of the bus log into buf: keeps the lock short for /api/log and the
 * WebSocket pushes. Returns the length, 0 = the ring moved (records overwritten). */
static size_t build_log_batch(char *buf, size_t cap, uint32_t *seq)
{
    struct kl_jw w;
    size_t n;
    uint32_t wrote = 0;

    kl_jw_init(&w, buf, cap, NULL, NULL);
    kl_jw_obj(&w, NULL);
    kl_jw_str(&w, "t", "logbatch");
    kl_jw_uint(&w, "next", app.log.next_seq);
    kl_jw_arr(&w, "frames");
    while (wrote < 24 && *seq < app.log.next_seq) {
        const struct kl_logrec *rec;
        uint32_t first = kl_logring_first(&app.log);

        if (*seq < first) {
            /* catch up past overwritten records; a gap ends the batch, so one batch
             * never mixes frames from both sides of it */
            if (wrote) {
                break;
            }
            *seq = first;
            continue;
        }
        rec = kl_logring_get(&app.log, *seq);
        if (!rec) {
            break;
        }
        kl_json_frame(&w, rec->t_us, (enum kl_src)rec->src, rec->d, rec->n, rec->ok);
        (*seq)++;
        wrote++;
    }
    kl_jw_arr_end(&w);
    kl_jw_uint(&w, "last", *seq ? *seq - 1u : 0u);
    kl_jw_obj_end(&w);
    n = kl_jw_end(&w);
    /* 0 = nothing new: h_log stops there and the ws task sends nothing */
    return wrote ? n : 0;
}

/* ---- GETs ---------------------------------------------------------------------- */

BUILT(h_state, b_state, build_state)
BUILT(h_settings, b_other, build_settings)
BUILT(h_alarmlog, b_other, build_alarmlog)
BUILT(h_jobs, b_other, build_jobs)

/* Reads the index of "?from=SEQ"; -1 if the key is absent or the value is not a
 * number (the only query parameter the API defines, so a small parser is enough). */
static long query_from(const char *q)
{
    const char *s = q;
    long v = 0;
    int digits = 0;

    while (s) {
        if (strncmp(s, "from=", 5) == 0) {
            const char *p = s + 5;

            while (*p >= '0' && *p <= '9') {
                v = v * 10 + (*p++ - '0');
                digits++;
            }
            break;
        }
        s = strchr(s, '&');
        if (s) {
            s++;
        }
    }
    return digits ? v : -1;
}

/* /api/log: the stored frames from a sequence number on, as logbatch objects.
 * ?from=SEQ (default 0: the oldest kept). One connection, several chunks. */
static esp_err_t h_log(httpd_req_t *r)
{
    size_t ql = httpd_req_get_url_query_len(r) + 1;
    char q[64];
    uint32_t seq, end;
    esp_err_t err;

    seq = ql <= sizeof q && httpd_req_get_url_query_str(r, q, ql) == ESP_OK
              ? (uint32_t)query_from(q) : 0;
    httpd_resp_set_type(r, HTTPD_TYPE_JSON);
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    app_lock();
    end = app.log.next_seq;
    app_unlock();
    /* stop at what was stored when the request came in: on a slow link new frames
     * could otherwise keep this (the only HTTP) task busy for good. Newer frames
     * come over the WebSocket. */
    while (seq < end) {
        size_t n;

        app_lock();
        n = build_log_batch(b_log, sizeof b_log, &seq);
        app_unlock();
        if (!n) {
            break; /* nothing left (or the buffer is too small) */
        }
        err = httpd_resp_send_chunk(r, b_log, (ssize_t)n);
        if (err != ESP_OK) {
            return ESP_FAIL;
        }
    }
    return httpd_resp_send_chunk(r, NULL, 0);
}

/* ---- static files ---------------------------------------------------------------- */

static esp_err_t h_file(httpd_req_t *r, const uint8_t *start, const uint8_t *end,
                        const char *type)
{
    httpd_resp_set_type(r, type);
    return httpd_resp_send(r, (const char *)start, (ssize_t)(end - start));
}

static esp_err_t h_index(httpd_req_t *r)
{
    httpd_resp_set_type(r, "text/html");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    return httpd_resp_send(r, (const char *)index_html_start,
                           (ssize_t)(index_html_end - index_html_start));
}

static esp_err_t h_settings_csv(httpd_req_t *r)
{
    httpd_resp_set_hdr(r, "Cache-Control", "max-age=86400");
    return h_file(r, settings_csv_start, settings_csv_end, "text/csv");
}

static esp_err_t h_alarm_csv(httpd_req_t *r)
{
    httpd_resp_set_hdr(r, "Cache-Control", "max-age=86400");
    return h_file(r, alarm_csv_start, alarm_csv_end, "text/csv");
}

/* ---- POSTs ------------------------------------------------------------------------ */

/* ---- control password (auth.h; API.md "Password") ------------------------------ */

static int hexval(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 :
           c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

/* The X-Password header, percent-encoded (encodeURIComponent), decoded into out. */
static bool req_password(httpd_req_t *r, char *out, size_t cap)
{
    char raw[3 * AUTH_MAX_LEN + 1];
    size_t len = httpd_req_get_hdr_value_len(r, "X-Password"), n = 0;

    if (len == 0 || len >= sizeof raw ||
        httpd_req_get_hdr_value_str(r, "X-Password", raw, sizeof raw) != ESP_OK) {
        return false;
    }
    for (size_t i = 0; raw[i]; i++) {
        char c = raw[i];

        if (c == '%') {
            int hi = hexval(raw[i + 1]), lo = hi < 0 ? -1 : hexval(raw[i + 2]);

            if (lo < 0) {
                return false;
            }
            c = (char)(hi * 16 + lo);
            i += 2;
        }
        if (n + 1 >= cap || c == '\0') {
            return false;
        }
        out[n++] = c;
    }
    out[n] = '\0';
    return true;
}

/* true if no password is set or the request carries the right one */
static bool authed(httpd_req_t *r)
{
    char pw[AUTH_MAX_LEN + 1];

    if (!auth_enabled()) {
        return true;
    }
    return req_password(r, pw, sizeof pw) && auth_check(pw);
}

/* 401 without WWW-Authenticate, so a browser shows no login box of its own */
static esp_err_t respond_auth(httpd_req_t *r)
{
    static const char body[] = "{\"ok\":false,\"err\":\"auth\"}";

    httpd_resp_set_status(r, "401 Unauthorized");
    return json_plain(r, body, sizeof body - 1);
}

#define AUTH()                                                              \
    if (!authed(r)) {                                                       \
        return respond_auth(r);                                             \
    }

#define BODY(buf)                                                           \
    AUTH()                                                                  \
    char buf[256];                                                          \
    if (read_body(r, buf, sizeof buf) != ESP_OK) {                          \
        return respond_err(r, "body");                                      \
    }

/* GET: {"password":true} if one is set */
static esp_err_t h_auth_get(httpd_req_t *r)
{
    const char *b = auth_enabled() ? "{\"password\":true}" : "{\"password\":false}";

    return json_plain(r, b, strlen(b));
}

/* POST: checks the X-Password header only (login check for the page and HA) */
static esp_err_t h_auth_post(httpd_req_t *r)
{
    AUTH()
    return respond_ok_id(r, 0);
}

/* POST {"new":"..."}: sets, changes ("" removes) the password; needs the current one */
static esp_err_t h_password(httpd_req_t *r)
{
    BODY(body)
    char pw[AUTH_MAX_LEN + 1];

    if (!kl_jp_str(body, "new", pw, sizeof pw)) {
        return respond_err(r, "arg");
    }
    if (pw[0] && strlen(pw) < AUTH_MIN_LEN) {
        return respond_err(r, "short");
    }
    if (!auth_set(pw)) {
        return respond_err(r, "save");
    }
    return respond_ok_id(r, 0);
}

static esp_err_t h_setting(httpd_req_t *r)
{
    BODY(body)
    long i = 0, v = 0;
    int32_t id;
    esp_err_t out;

    kl_jp_int(body, "i", &i);
    kl_jp_int(body, "v", &v);
    if (i < 0 || i >= KL_SETTINGS || v < 0 || v > 255) {
        return respond_err(r, "arg");
    }
    app_lock();
    id = kl_bus_submit(&app.bus, KL_JOB_WRITE, (uint8_t)i, (uint8_t)v);
    app_unlock();
    if (id >= 0) {
        out = respond_ok_id(r, id);
    } else {
        out = respond_err(r, id == KL_E_UNKNOWN ? "unknown" :
                             id == KL_E_RANGE  ? "range"  :
                             id == KL_E_U16    ? "u16"    : "busy");
    }
    return out;
}

static esp_err_t h_relay(httpd_req_t *r)
{
    BODY(body)
#ifdef KL_BOARD_LILYGO
    (void)body;
    return respond_err(r, "board"); /* no SG relays on this board */
#else
    bool s1 = false, s2 = false;

    if (kl_jp_bool(body, "sg1", &s1)) {
        app_lock();
        app_set_sg(1, s1);
        app_unlock();
    }
    if (kl_jp_bool(body, "sg2", &s2)) {
        app_lock();
        app_set_sg(2, s2);
        app_unlock();
    }
    return respond_ok_id(r, 0);
#endif
}

static esp_err_t h_mode(httpd_req_t *r)
{
    BODY(body)
    char mode[16];
    enum kl_mode want;

    if (!kl_jp_str(body, "mode", mode, sizeof mode)) {
        return respond_err(r, "arg");
    }
    want = strcmp(mode, "bridge") == 0 ? KL_MODE_BRIDGE : KL_MODE_BYPASS;
#ifdef KL_BOARD_LILYGO
    if (want == KL_MODE_BRIDGE) {
        return respond_err(r, "board"); /* one transceiver, no relays to separate */
    }
#endif
    app_lock();
    kl_bus_set_mode(&app.bus, want);
    app_unlock();
    return respond_ok_id(r, 0);
}

static esp_err_t h_alarm_reset(httpd_req_t *r)
{
    BODY(body)
    long n = -1;
    bool all = false;
    unsigned queued = 0;

    kl_jp_int(body, "n", &n);
    kl_jp_bool(body, "all", &all);
    if (!all && n < 0) {
        return respond_err(r, "arg");
    }
    app_lock();
    if (all) {
        /* leave one queue slot free in case the TFT bus worker wants one */
        for (unsigned i = 0; i < KL_ALARMS_MAX && queued < KL_QUEUE - 1u; i++) {
            if (kl_alarm_active(&app.m, i) &&
                kl_bus_submit(&app.bus, KL_JOB_RESET_ALARM, (uint8_t)i, 0) > 0) {
                queued++;
            }
        }
    } else if (n < KL_ALARMS_MAX &&
               kl_bus_submit(&app.bus, KL_JOB_RESET_ALARM, (uint8_t)n, 0) > 0) {
        queued = 1;
    }
    app_unlock();
    if (!queued) {
        return respond_err(r, "none");
    }
    return respond_ok_id(r, (int32_t)queued); /* n of jobs; poll /api/jobs for results */
}

static esp_err_t h_alarmlog_fetch(httpd_req_t *r)
{
    BODY(body)
    bool clear = false;
    int32_t id;
    esp_err_t out;

    (void)kl_jp_bool(body, "clear", &clear);
    app_lock();
    id = kl_bus_submit(&app.bus, clear ? KL_JOB_CLEAR_LOG : KL_JOB_LOG, 0, 0);
    app_unlock();
    if (id >= 0) {
        out = respond_ok_id(r, id);
    } else {
        out = respond_err(r, "busy");
    }
    return out;
}

static esp_err_t h_refresh(httpd_req_t *r)
{
    AUTH()
    int32_t id;

    app_lock();
    id = kl_bus_submit(&app.bus, KL_JOB_READ_ALL, 0, 0);
    app_unlock();
    if (id >= 0) {
        return respond_ok_id(r, id);
    }
    return respond_err(r, "busy");
}

/* {"cal":1..3,"day":0..6,"mask":hours} -> one 'D' 65 write plus its read-back */
static esp_err_t h_calendar(httpd_req_t *r)
{
    BODY(body)
    long cal = 0, day = -1, mask = -1;
    int32_t id;

    kl_jp_int(body, "cal", &cal);
    kl_jp_int(body, "day", &day);
    kl_jp_int(body, "mask", &mask);
    if (cal < 1 || cal > 3 || day < 0 || day > 6 || mask < 0 || mask > 0xFFFFFFL) {
        return respond_err(r, "arg");
    }
    app_lock();
    id = kl_bus_submit_cal(&app.bus, (uint8_t)((cal - 1) * 7 + day), (uint32_t)mask);
    app_unlock();
    if (id >= 0) {
        return respond_ok_id(r, id);
    }
    return respond_err(r, id == KL_E_ARG ? "arg" : "busy");
}

/* re-read all three calendars ('D' 64 0..20, one per quiet window) */
static esp_err_t h_calendar_refresh(httpd_req_t *r)
{
    AUTH()
    int32_t id;

    app_lock();
    id = kl_bus_submit(&app.bus, KL_JOB_CAL_READ, 0, 0);
    app_unlock();
    if (id >= 0) {
        return respond_ok_id(r, id);
    }
    return respond_err(r, "busy");
}

static void wifi_restart_cb(void *arg)
{
    (void)arg;
    request_restart(); /* the ws task restarts us after the timer ran */
}

static esp_err_t h_wifi(httpd_req_t *r)
{
    BODY(body)
    char ssid[33], pass[64];
    esp_timer_handle_t t;
    static const esp_timer_create_args_t ta = { .callback = wifi_restart_cb,
                                                .name = "rst" };

    if (!kl_jp_str(body, "ssid", ssid, sizeof ssid) ||
        !kl_jp_str(body, "pass", pass, sizeof pass)) {
        return respond_err(r, "arg");
    }
    if (!wifi_save(ssid, pass)) {
        return respond_err(r, "save");
    }
    /* answer first, then drop the link; the ws task restarts us 2 s after the save */
    ESP_ERROR_CHECK(esp_timer_create(&ta, &t));
    ESP_ERROR_CHECK(esp_timer_start_once(t, 500000));
    esp_wifi_disconnect();
    return respond_ok_id(r, 0);
}

/* POST /api/ota: the raw app image (Content-Length) is written to the spare slot and
 * only then selected for boot; answers {"ok":true,"version":"..."} and restarts ~1 s
 * later. Refused unless the bus is in bypass: writing flash stalls the bus task, which
 * in bridge mode would break the forwarded display link (README.md "Firmware update"). */
static esp_err_t h_ota(httpd_req_t *r)
{
    static char buf[4096];
    char version[40];
    const char *err;
    size_t got = 0, total = r->content_len;
    bool bypass;

    AUTH()
    if (total == 0) {
        return respond_err(r, "body");
    }
    app_lock();
    bypass = app.bus.mode == KL_MODE_BYPASS && !app.bus.mode_pending;
    app_unlock();
    if (!bypass) {
        return respond_err(r, "mode");
    }
    err = ota_begin(total);
    if (err) {
        return respond_err(r, err);
    }
    while (got < total) {
        size_t want = total - got;
        int k;

        if (want > sizeof buf) {
            want = sizeof buf;
        }
        k = httpd_req_recv(r, buf, want);
        if (k == HTTPD_SOCK_ERR_TIMEOUT) {
            continue;
        }
        if (k <= 0) {
            ota_abort();
            return respond_err(r, "recv");
        }
        err = ota_write(buf, (size_t)k);
        if (err) {
            ota_abort();
            return respond_err(r, err);
        }
        got += (size_t)k;
    }
    err = ota_end(version, sizeof version);
    if (err) {
        return respond_err(r, err);
    }
    request_restart();
    return respond_ok_version(r, version);
}

/* ---- WebSocket ------------------------------------------------------------------ */

static struct ws_client *ws_find(int fd)
{
    for (unsigned i = 0; i < WS_CLIENTS; i++) {
        if (ws[i].fd == fd) {
            return &ws[i];
        }
    }
    return NULL;
}

static void ws_send(int fd, const char *d, size_t n)
{
    httpd_ws_frame_t pkt = {
        .final = true, .fragmented = false, .type = HTTPD_WS_TYPE_TEXT,
        .payload = (uint8_t *)d, .len = n,
    };

    if (httpd_ws_send_frame_async(httpd, fd, &pkt) != ESP_OK) {
        struct ws_client *c = ws_find(fd);

        if (c) {
            c->stale = true; /* closed; swept by the push loop */
        }
        ESP_LOGD(TAG, "ws send to fd %d failed", fd);
    }
}

static void ws_sweep(void)
{
    for (unsigned i = 0; i < WS_CLIENTS; i++) {
        if (ws[i].fd >= 0 && ws[i].stale) {
            ESP_LOGI(TAG, "ws client %d gone", ws[i].fd);
            ws[i] = (struct ws_client){ .fd = -1 };
        }
    }
}

/* Sends one broadcast message to every live client (built under the lock). */
static void ws_broadcast(size_t (*build)(char *, size_t))
{
    unsigned idx[WS_CLIENTS];
    unsigned n_live = 0;
    size_t n;

    app_lock();
    n = build(b_push, sizeof b_push);
    app_unlock();
    if (!n) {
        return;
    }
    for (unsigned i = 0; i < WS_CLIENTS; i++) {
        if (ws[i].fd >= 0 && !ws[i].stale) {
            idx[n_live++] = i; /* the table can change while we send; index first */
        }
    }
    for (unsigned i = 0; i < n_live; i++) {
        ws_send(ws[idx[i]].fd, b_push, n);
    }
}

/* The push loop: 1 Hz full state, streamed bus frames for log subscribers, the
 * results of every finished job, and settings/alarmlog after changes. */
static void ws_task(void *arg)
{
    (void)arg;
    for (;;) {
        int64_t now_us = esp_timer_get_time();

        vTaskDelay(pdMS_TO_TICKS(100));
        if (!httpd) {
            continue;
        }
        ws_sweep();
        if (restart_pending && now_us - restart_at > 1000000LL) {
            esp_restart();
        }
        for (unsigned i = 0; i < WS_CLIENTS; i++) {
            struct ws_client *c = &ws[i];

            if (c->fd < 0 || c->stale) {
                continue;
            }
            if (c->want_state || now_us - c->last_state_us >= 1000000LL) {
                size_t n;

                app_lock();
                n = build_state(b_push, sizeof b_push);
                app_unlock();
                if (n) {
                    ws_send(c->fd, b_push, n);
                    c->last_state_us = now_us;
                    c->want_state = false;
                }
            }
            if (c->log && c->last_seq < app.log.next_seq) {
                size_t n;

                app_lock();
                n = build_log_batch(b_push, sizeof b_push, &c->last_seq);
                app_unlock();
                if (n) {
                    ws_send(c->fd, b_push, n);
                }
            }
            if (app.n_results != c->last_results) {
                struct kl_jw w;
                size_t n;
                uint32_t lo;

                app_lock();
                /* more than APP_RESULTS finished since the last push means the oldest
                 * are gone; report what is kept, from the start of this client's range */
                lo = c->last_results + APP_RESULTS < app.n_results
                         ? app.n_results - APP_RESULTS
                         : c->last_results;
                kl_jw_init(&w, b_push, sizeof b_push, NULL, NULL);
                kl_jw_obj(&w, NULL);
                kl_jw_str(&w, "t", "jobs");
                kl_jw_arr(&w, "jobs");
                for (uint32_t k = lo; k < app.n_results; k++) {
                    const struct app_result *j = &app.results[k % APP_RESULTS];

                    kl_jw_obj(&w, NULL);
                    kl_jw_uint(&w, "id", j->id);
                    kl_jw_str(&w, "type", kl_job_type_name((enum kl_job_type)j->type));
                    kl_jw_uint(&w, "i", j->a);
                    kl_jw_uint(&w, "v", j->v);
                    kl_jw_str(&w, "res", kl_job_result_name((enum kl_job_result)j->result));
                    kl_jw_int(&w, "value", j->value);
                    kl_jw_uint(&w, "ago_ms",
                               (unsigned long)((now_us - (int64_t)j->t_us) / 1000u));
                    kl_jw_obj_end(&w);
                }
                kl_jw_arr_end(&w);
                kl_jw_obj_end(&w);
                n = kl_jw_end(&w);
                c->last_results = app.n_results;
                app_unlock();
                if (n) {
                    ws_send(c->fd, b_push, n);
                }
            }
        }
        if (app.dirty_settings || app.dirty_log) {
            bool settings, log;

            app_lock();
            settings = app.dirty_settings;
            log = app.dirty_log;
            app.dirty_settings = app.dirty_log = false;
            app_unlock();
            if (settings) {
                ws_broadcast(build_settings);
            }
            if (log) {
                ws_broadcast(build_alarmlog);
            }
        }
    }
}

/* /ws: the handshake is automatic (is_websocket); this then receives the client's
 * {"log":true|false} messages and any control frames. */
static esp_err_t h_ws(httpd_req_t *r)
{
    if (r->method == HTTP_GET) {
        struct ws_client *c = ws_find(httpd_req_to_sockfd(r));

        if (!c) {
            for (unsigned i = 0; i < WS_CLIENTS; i++) {
                if (ws[i].fd < 0 || ws[i].stale) {
                    c = &ws[i];
                    break;
                }
            }
        }
        if (!c) {
            ESP_LOGW(TAG, "ws: client table full");
            return ESP_FAIL; /* reject; the browser can retry */
        }
        *c = (struct ws_client){ .fd = httpd_req_to_sockfd(r), .want_state = true,
                                 .last_results = app.n_results,
                                 .last_seq = app.log.next_seq };
        ESP_LOGI(TAG, "ws client %d connected", c->fd);
        return ESP_OK;
    }
    {
        httpd_ws_frame_t pkt;
        struct ws_client *c = ws_find(httpd_req_to_sockfd(r));

        if (!c) {
            return ESP_OK; /* not ours */
        }
        memset(&pkt, 0, sizeof pkt);
        /* first call with max_len 0: only the frame header is read */
        if (httpd_ws_recv_frame(r, &pkt, 0) != ESP_OK) {
            c->stale = true;
            return ESP_OK;
        }
        if (pkt.len == 0 || pkt.len > WS_RX_CAP ||
            pkt.type != HTTPD_WS_TYPE_TEXT) {
            return ESP_OK; /* control frames (ping/pong/close) or too large */
        }
        pkt.payload = (uint8_t *)ws_rx;
        if (httpd_ws_recv_frame(r, &pkt, pkt.len) != ESP_OK) {
            c->stale = true;
            return ESP_OK;
        }
        ws_rx[pkt.len] = '\0';
        if (strncmp(ws_rx, "{\"log\"", 6) == 0) {
            bool on = strstr(ws_rx, "true") != NULL;

            app_lock();
            c->log = on;
            if (on) {
                c->last_seq = app.log.next_seq; /* from now on; /api/log has the rest */
            }
            app_unlock();
            ESP_LOGI(TAG, "ws client %d log=%d", c->fd, on);
        }
        return ESP_OK;
    }
}

/* ---- setup ------------------------------------------------------------------------ */

static const httpd_uri_t URIS[] = {
    { .uri = "/", .method = HTTP_GET, .handler = h_index },
    { .uri = "/settings.csv", .method = HTTP_GET, .handler = h_settings_csv },
    { .uri = "/alarm_codes.csv", .method = HTTP_GET, .handler = h_alarm_csv },
    { .uri = "/api/state", .method = HTTP_GET, .handler = h_state },
    { .uri = "/api/settings", .method = HTTP_GET, .handler = h_settings },
    { .uri = "/api/alarmlog", .method = HTTP_GET, .handler = h_alarmlog },
    { .uri = "/api/jobs", .method = HTTP_GET, .handler = h_jobs },
    { .uri = "/api/log", .method = HTTP_GET, .handler = h_log },
    { .uri = "/ws", .method = HTTP_GET, .handler = h_ws, .is_websocket = true,
      .handle_ws_control_frames = true },
    { .uri = "/api/setting", .method = HTTP_POST, .handler = h_setting },
    { .uri = "/api/relay", .method = HTTP_POST, .handler = h_relay },
    { .uri = "/api/mode", .method = HTTP_POST, .handler = h_mode },
    { .uri = "/api/alarms/reset", .method = HTTP_POST, .handler = h_alarm_reset },
    { .uri = "/api/alarmlog/fetch", .method = HTTP_POST, .handler = h_alarmlog_fetch },
    { .uri = "/api/refresh", .method = HTTP_POST, .handler = h_refresh },
    { .uri = "/api/calendar", .method = HTTP_POST, .handler = h_calendar },
    { .uri = "/api/calendar/refresh", .method = HTTP_POST, .handler = h_calendar_refresh },
    { .uri = "/api/wifi", .method = HTTP_POST, .handler = h_wifi },
    { .uri = "/api/ota", .method = HTTP_POST, .handler = h_ota },
    { .uri = "/api/auth", .method = HTTP_GET, .handler = h_auth_get },
    { .uri = "/api/auth", .method = HTTP_POST, .handler = h_auth_post },
    { .uri = "/api/password", .method = HTTP_POST, .handler = h_password },
};

void web_start(void)
{
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();

    for (unsigned i = 0; i < WS_CLIENTS; i++) {
        ws[i].fd = -1;
    }
    auth_init();
    cfg.max_uri_handlers = sizeof URIS / sizeof URIS[0] + 2;
    cfg.stack_size = 8192; /* the page and the tables go out from flash, not stack */
    cfg.lru_purge_enable = true;
    ESP_ERROR_CHECK(httpd_start(&httpd, &cfg));
    for (unsigned i = 0; i < sizeof URIS / sizeof URIS[0]; i++) {
        ESP_ERROR_CHECK(httpd_register_uri_handler(httpd, &URIS[i]));
    }
    xTaskCreate(ws_task, "ws", 4096, NULL, 5, NULL);
    ESP_LOGI(TAG, "http server on");
}
