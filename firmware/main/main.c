/* Klimadan Nordic Modbus Bridge firmware: listens to / forwards the TFT <-> bottom-board RS485 link,
 * sends its own requests in the quiet windows (core/kl_bus.c) and serves the web page,
 * the REST API and the WebSocket (web.c). See firmware/README.md and API.md. */
#include <string.h>
#include <time.h>

#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs_flash.h"

#include "app.h"
#include "board.h"
#include "discovery.h"
#include "web.h"
#include "wifi.h"

static const char *TAG = "bridge";

struct app app;
static SemaphoreHandle_t lock;

void app_lock(void)
{
    xSemaphoreTake(lock, portMAX_DELAY);
}

void app_unlock(void)
{
    xSemaphoreGive(lock);
}

void app_set_sg(int which, bool on)
{
    if (which == 1) {
        app.sg1 = on;
        board_relay(PIN_SG1, on);
    } else if (which == 2) {
        app.sg2 = on;
        board_relay(PIN_SG2, on);
    }
    ESP_LOGI(TAG, "SG%d %s", which, on ? "on" : "off");
}

void app_fill_ext(struct kl_ext *x)
{
    memset(x, 0, sizeof *x);
    x->now_us = (uint64_t)esp_timer_get_time();
    x->sg1 = app.sg1;
    x->sg2 = app.sg2;
    x->wifi_ap = wifi_ap_active();
    x->rssi = wifi_rssi();
    x->fw_version = esp_app_get_description()->version;
    x->board = KL_BOARD_NAME;
    x->mac = discovery_mac();
}

/* ---- bus callbacks (called from the bus task with the lock held) ---- */

static void io_send(void *ctx, enum kl_port port, const uint8_t *d, size_t n)
{
    (void)ctx;
    board_send(port, d, n);
}

static void io_relays(void *ctx, bool on)
{
    (void)ctx;
    board_relay(PIN_BYPASS, on);
}

static void io_frame(void *ctx, enum kl_src src, const uint8_t *raw, size_t n, bool ok,
                     uint64_t now)
{
    (void)ctx;
    kl_logring_add(&app.log, src, raw, n, ok, now);
}

static void io_job(void *ctx, const struct kl_job *j, enum kl_job_result r, int value)
{
    struct app_result *res = &app.results[app.n_results % APP_RESULTS];

    (void)ctx;
    *res = (struct app_result){ j->id, j->type, j->a, j->v, (uint8_t)r, value,
                                (uint64_t)esp_timer_get_time() };
    app.n_results++;
    ESP_LOGI(TAG, "job %lu %s(%u, %u): %s %d", (unsigned long)j->id,
             kl_job_type_name((enum kl_job_type)j->type), j->a, j->v, kl_job_result_name(r),
             value);
}

static void io_changed(void *ctx, unsigned ch, int idx)
{
    (void)ctx;
    (void)idx;
    if (ch & (KL_CH_SETTING | KL_CH_CALENDAR)) {
        app.dirty_settings = true;
    }
    if (ch & KL_CH_LOG) {
        app.dirty_log = true;
    }
}

static void io_mode(void *ctx, enum kl_mode m, const char *why)
{
    (void)ctx;
    app.mode_why = why;
    ESP_LOGW(TAG, "bus mode %s (%s)", kl_mode_name(m), why);
}

static const struct kl_bus_io IO = { io_send, io_relays, io_frame, io_job, io_changed, io_mode };

static void bus_task(void *arg)
{
    uint8_t buf[256];

    (void)arg;
    for (;;) {
        /* U1 blocks for at most one tick, so the timers below run every millisecond */
        int n1 = board_read(KL_PORT_TFT, buf, sizeof buf, 1);
        uint64_t now = (uint64_t)esp_timer_get_time();

        app_lock();
        if (n1 > 0) {
            kl_bus_rx(&app.bus, KL_PORT_TFT, buf, (size_t)n1, now);
        }
        app_unlock();
        {
            int n2 = board_read(KL_PORT_BOARD, buf, sizeof buf, 0);
            now = (uint64_t)esp_timer_get_time();
            app_lock();
            if (n2 > 0) {
                kl_bus_rx(&app.bus, KL_PORT_BOARD, buf, (size_t)n2, now);
            }
            kl_bus_tick(&app.bus, now);
            app_unlock();
        }
        if (n1 <= 0) {
            taskYIELD();
        }
    }
}

/* The 'G' 18 read-outs (EXV, superheat, currents, inverter) come only while the TFT
 * shows its "Udlæsninger" pages 3/4 — so in BRIDGE mode the bridge reads them itself,
 * once a minute, not while fresh data is coming in. The job's requests go out one per
 * quiet window; replies to them are never passed on to the TFT segment — while the
 * read is queued, and for KL_G18_QUIET_US after our last request (core/kl_bus.c),
 * because the board answers up to ~120 ms late and a forwarded late reply can collide
 * with the TFT's own frames. In BYPASS the shared wire would carry that reply between
 * the TFT's frames, where it corrupted the TFT's ACK (4 bad frames in 40 s on
 * 2026-11-14, rs485_protocol.md §5 'G'; README.md, first run) — the bridge only
 * decodes the replies to the TFT's own requests there, and a switch to bypass waits
 * out the quiet time before the relays open. The one-transceiver LilyGO build cannot
 * enter BRIDGE mode (web.c refuses it), so it never polls either. */
#define G18_POLL_BRIDGE 1
#define G18_FRESH_US 30000000ull
#define POLL_PERIOD_US 60000000ull

static void poll_cb(void *arg)
{
    uint64_t now = (uint64_t)esp_timer_get_time();
    uint64_t seen;

    (void)arg;
    app_lock();
    seen = app.m.seen_us[KL_G_G18];
    if (G18_POLL_BRIDGE && app.bus.mode == KL_MODE_BRIDGE &&
        !kl_bus_has_job(&app.bus, KL_JOB_G18_READ) &&
        (!seen || now - seen > G18_FRESH_US)) {
        kl_bus_submit(&app.bus, KL_JOB_G18_READ, 0, 0);
    }
    app_unlock();
}

/* the bridge's own local time, for the bus 'X' rewrite (kl_bus.h): the board's
 * calendars then run on SNTP time instead of the display's RTC. Unsynced
 * (before SNTP has landed, or nonsense) -> false, the display's time passes
 * through. The weekday is the display's convention, Monday=0 (measured on the
 * live bus, 2026-12-10). */
static bool app_time_source(void *ctx, struct kl_time *out)
{
    time_t t = time(NULL);
    struct tm tm;

    (void)ctx;
    if (t < 1767225600) {              /* before 2026-01-01: SNTP not landed yet */
        return false;
    }
    localtime_r(&t, &tm);
    *out = (struct kl_time){ 0, tm.tm_sec, tm.tm_min, tm.tm_hour,
                             tm.tm_mday, tm.tm_mon + 1, tm.tm_year % 100,
                             (uint8_t)((tm.tm_wday + 6) % 7) };
    return true;
}

void app_main(void)
{
    esp_err_t err = nvs_flash_init();
    esp_timer_handle_t poll_timer;
    const esp_timer_create_args_t poll_args = { .callback = poll_cb, .name = "poll" };

    board_init(); /* relays off before anything else */
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        /* this loses the Wi-Fi settings and the password: say so (partitions.csv) */
        ESP_LOGW(TAG, "NVS not accepted (%s): erased, settings lost", esp_err_to_name(err));
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    lock = xSemaphoreCreateMutex();
    kl_model_init(&app.m);
    kl_logring_init(&app.log);
    kl_bus_init(&app.bus, &app.m, &IO, NULL);
    kl_bus_set_time_source(&app.bus, app_time_source, NULL);
    ESP_LOGI(TAG, "firmware %s, bus in bypass", esp_app_get_description()->version);

    /* the bus gets core 1 to itself; Wi-Fi and the web server run on core 0 */
    xTaskCreatePinnedToCore(bus_task, "bus", 4096, NULL, configMAX_PRIORITIES - 2, NULL, 1);

    ESP_ERROR_CHECK(esp_timer_create(&poll_args, &poll_timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(poll_timer, POLL_PERIOD_US));

    (void)discovery_mac(); /* fixed before the web tasks read it */
    wifi_start();
    discovery_start();
    web_start();

    /* fill the settings table and the calendars now instead of waiting for the TFT */
    app_lock();
    kl_bus_submit(&app.bus, KL_JOB_READ_ALL, 0, 0);
    kl_bus_submit(&app.bus, KL_JOB_CAL_READ, 0, 0);
    app_unlock();

    /* An image installed over the air boots in "pending verify": confirm it now that
     * the bridge is up, or the bootloader rolls back to the previous image on the next
     * reset (CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE). No-op after a USB flash. */
    if (esp_ota_mark_app_valid_cancel_rollback() == ESP_OK) {
        ESP_LOGI(TAG, "over-the-air image confirmed");
    }
}
