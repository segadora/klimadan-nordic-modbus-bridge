#include "discovery.h"

#include <stdio.h>

#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "mdns.h"

static const char *TAG = "mdns";

/* Service type _klimadan-n10c._tcp: Home Assistant's manifest matches it. TXT: mac (the id
 * Home Assistant keys the bridge on), board, fw, path. */
#define SERVICE  "_klimadan-n10c"
#define HOST     "klimadan-nordic-10c"
#define INSTANCE "Klimadan Nordic Modbus Bridge"

static char mac_str[18];

const char *discovery_mac(void)
{
    if (!mac_str[0]) {
        uint8_t m[6];

        if (esp_read_mac(m, ESP_MAC_WIFI_STA) == ESP_OK) {
            snprintf(mac_str, sizeof mac_str, "%02x:%02x:%02x:%02x:%02x:%02x", m[0], m[1],
                     m[2], m[3], m[4], m[5]);
        }
    }
    return mac_str;
}

void discovery_start(void)
{
    mdns_txt_item_t txt[] = {
        { "mac", discovery_mac() },
        { "board", KL_BOARD_NAME },
        { "fw", esp_app_get_description()->version },
        { "path", "/" },
    };
    esp_err_t err = mdns_init();

    if (err == ESP_OK) {
        err = mdns_hostname_set(HOST);
    }
    if (err == ESP_OK) {
        err = mdns_instance_name_set(INSTANCE);
    }
    if (err == ESP_OK) {
        err = mdns_service_add(INSTANCE, SERVICE, "_tcp", 80, txt, sizeof txt / sizeof txt[0]);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "mDNS not started: %s", esp_err_to_name(err));
        return;
    }
    ESP_LOGI(TAG, "%s.local, %s._tcp, mac %s", HOST, SERVICE, mac_str);
}
