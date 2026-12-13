#include "wifi.h"

#include <string.h>
#include <time.h>
#include <stdlib.h>   /* setenv */

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_sntp.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "nvs.h"

static const char *TAG = "wifi";
#define AP_SSID "klimadan-nordic-modbus-bridge"
#define HOSTNAME "klimadan-nordic-10c"   /* DHCP name; same as the mDNS host */
#define AP_AFTER_US (30 * 1000000LL)

static bool have_creds, connected, ap_on;
static esp_timer_handle_t ap_timer;

static void start_ap(void)
{
    wifi_config_t ap = { 0 };

    if (ap_on) {
        return;
    }
    strcpy((char *)ap.ap.ssid, AP_SSID);
    ap.ap.ssid_len = (uint8_t)strlen(AP_SSID);
    ap.ap.channel = 1;
    ap.ap.max_connection = 2;
    ap.ap.authmode = WIFI_AUTH_OPEN;
    ESP_ERROR_CHECK(esp_wifi_set_mode(have_creds ? WIFI_MODE_APSTA : WIFI_MODE_AP));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap));
    ap_on = true;
    ESP_LOGW(TAG, "set-up access point \"%s\" on, http://192.168.4.1/", AP_SSID);
}

static void ap_timer_cb(void *arg)
{
    (void)arg;
    if (!connected) {
        start_ap();
    }
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    (void)data;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        connected = false;
        esp_wifi_connect(); /* keep trying; the AP timer covers a long outage */
        if (!ap_on && !esp_timer_is_active(ap_timer)) {
            esp_timer_start_once(ap_timer, AP_AFTER_US);
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *e = data;
        connected = true;
        esp_timer_stop(ap_timer);
        ESP_LOGI(TAG, "connected, http://" IPSTR "/", IP2STR(&e->ip_info.ip));
        sntp_start();
        if (ap_on) {
            /* the set-up AP is no longer needed */
            esp_wifi_set_mode(WIFI_MODE_STA);
            ap_on = false;
        }
    }
}

static bool load(wifi_config_t *sta)
{
    nvs_handle_t h;
    size_t n1 = sizeof sta->sta.ssid, n2 = sizeof sta->sta.password;
    bool ok;

    if (nvs_open("wifi", NVS_READONLY, &h) != ESP_OK) {
        return false;
    }
    ok = nvs_get_str(h, "ssid", (char *)sta->sta.ssid, &n1) == ESP_OK &&
         nvs_get_str(h, "pass", (char *)sta->sta.password, &n2) == ESP_OK &&
         sta->sta.ssid[0];
    nvs_close(h);
    return ok;
}

bool wifi_save(const char *ssid, const char *pass)
{
    nvs_handle_t h;
    bool ok;

    if (strlen(ssid) == 0 || strlen(ssid) > 32 || strlen(pass) > 63) {
        return false;
    }
    if (nvs_open("wifi", NVS_READWRITE, &h) != ESP_OK) {
        return false;
    }
    ok = nvs_set_str(h, "ssid", ssid) == ESP_OK && nvs_set_str(h, "pass", pass) == ESP_OK &&
         nvs_commit(h) == ESP_OK;
    nvs_close(h);
    return ok;
}

void wifi_start(void)
{
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    wifi_config_t sta = { 0 };
    esp_netif_t *sta_if;
    const esp_timer_create_args_t targs = { .callback = ap_timer_cb, .name = "ap" };

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    sta_if = esp_netif_create_default_wifi_sta();
    esp_netif_create_default_wifi_ap();
    esp_netif_set_hostname(sta_if, HOSTNAME);
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL));
    ESP_ERROR_CHECK(esp_timer_create(&targs, &ap_timer));

    have_creds = load(&sta);
    if (have_creds) {
        sta.sta.threshold.authmode = WIFI_AUTH_OPEN;
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta));
        ESP_ERROR_CHECK(esp_timer_start_once(ap_timer, AP_AFTER_US));
        ESP_LOGI(TAG, "connecting to \"%s\"", (const char *)sta.sta.ssid);
    } else {
        ESP_LOGW(TAG, "no credentials stored");
        start_ap();
    }
    ESP_ERROR_CHECK(esp_wifi_start());
    /* no modem sleep: keeps WebSocket latency low; the bridge runs from the cable */
    esp_wifi_set_ps(WIFI_PS_NONE);
}

bool wifi_ap_active(void)
{
    return ap_on;
}

#define KL_NTP_SERVER "pool.ntp.org"
#define KL_TZ "CET-1CEST,M3.5.0,M10.5.0/3"   /* Europe/Copenhagen, DST aware */

/* start SNTP once an IP is up: the bridge's local time then feeds the board's
 * calendars (kl_bus's 'X' rewrite). Idempotent: the handler can fire again. */
void sntp_start(void)
{
    static bool started = false;

    if (started) {
        return;
    }
    started = true;
    setenv("TZ", KL_TZ, 1);
    tzset();
    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, KL_NTP_SERVER);
    esp_sntp_init();
    ESP_LOGI(TAG, "SNTP started, server %s, TZ %s", KL_NTP_SERVER, KL_TZ);
}

int wifi_rssi(void)
{
    wifi_ap_record_t ap;

    if (!connected || esp_wifi_sta_get_ap_info(&ap) != ESP_OK) {
        return 0;
    }
    return ap.rssi;
}
