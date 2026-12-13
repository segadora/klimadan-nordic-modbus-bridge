/* Firmware update (OTA), see ota.h. Thin wrapper around the ESP-IDF app_update API so
 * web.c stays free of flash details. */
#include <stdio.h>
#include <string.h>

#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_ota_ops.h"

#include "ota.h"

static const char *TAG = "ota";

static esp_ota_handle_t handle;
static const esp_partition_t *target;
static size_t received, expected;

bool ota_busy(void)
{
    return handle != 0;
}

const char *ota_begin(size_t total)
{
    if (handle) {
        return "busy";
    }
    target = esp_ota_get_next_update_partition(NULL);
    if (!target) {
        return "nopart";
    }
    if (total == 0 || total > target->size) {
        return "size";
    }
    if (esp_ota_begin(target, total, &handle) != ESP_OK) {
        handle = 0;
        return "begin";
    }
    received = 0;
    expected = total;
    ESP_LOGI(TAG, "receiving %u bytes into %s", (unsigned)total, target->label);
    return NULL;
}

const char *ota_write(const void *data, size_t len)
{
    if (!handle) {
        return "nobegin";
    }
    if (len > expected - received) {
        return "size";
    }
    if (esp_ota_write(handle, data, len) != ESP_OK) {
        return "write";
    }
    received += len;
    return NULL;
}

const char *ota_end(char *version, size_t vcap)
{
    const esp_app_desc_t *cur = esp_app_get_description();
    esp_app_desc_t desc;

    if (!handle) {
        return "nobegin";
    }
    if (received != expected) {
        ota_abort();
        return "short";
    }
    /* esp_ota_end checks the image magic and checksum; a bad image never boots. */
    if (esp_ota_end(handle) != ESP_OK) {
        handle = 0;
        return "invalid";
    }
    handle = 0;
    if (esp_ota_get_partition_description(target, &desc) != ESP_OK) {
        return "desc";
    }
    /* Same project as the running image: refuses an unrelated app by mistake. */
    if (strcmp(desc.project_name, cur->project_name) != 0) {
        return "wrong";
    }
    if (version && vcap) {
        snprintf(version, vcap, "%s", desc.version);
    }
    if (esp_ota_set_boot_partition(target) != ESP_OK) {
        return "setboot";
    }
    ESP_LOGI(TAG, "image %s accepted; it boots after the restart", desc.version);
    return NULL;
}

void ota_abort(void)
{
    if (handle) {
        esp_ota_abort(handle);
        handle = 0;
    }
}
