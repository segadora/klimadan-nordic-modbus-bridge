/* Optional control password (auth.h). */
#include <string.h>

#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "mbedtls/sha256.h"
#include "nvs.h"

#include "auth.h"

static const char *TAG = "auth";

#define NS        "auth"
#define SALT_LEN  16u
#define HASH_LEN  32u
#define LOCK_US   1000000LL /* after a wrong password */

static bool enabled;
static uint8_t salt[SALT_LEN], hash[HASH_LEN];
static int64_t locked_until;

static void digest(const uint8_t *s, const char *pw, uint8_t out[HASH_LEN])
{
    mbedtls_sha256_context c;

    mbedtls_sha256_init(&c);
    mbedtls_sha256_starts(&c, 0);
    mbedtls_sha256_update(&c, s, SALT_LEN);
    mbedtls_sha256_update(&c, (const uint8_t *)pw, strlen(pw));
    mbedtls_sha256_finish(&c, out);
    mbedtls_sha256_free(&c);
}

void auth_init(void)
{
    nvs_handle_t h;
    size_t ns = SALT_LEN, nh = HASH_LEN;

    enabled = false;
    if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) {
        return; /* never set */
    }
    enabled = nvs_get_blob(h, "salt", salt, &ns) == ESP_OK && ns == SALT_LEN &&
              nvs_get_blob(h, "hash", hash, &nh) == ESP_OK && nh == HASH_LEN;
    nvs_close(h);
    ESP_LOGI(TAG, "control password %s", enabled ? "set" : "not set");
}

bool auth_enabled(void)
{
    return enabled;
}

bool auth_check(const char *pw)
{
    uint8_t d[HASH_LEN], diff = 0;
    int64_t now = esp_timer_get_time();

    if (!enabled) {
        return true;
    }
    if (now < locked_until || !pw) {
        return false;
    }
    digest(salt, pw, d);
    for (unsigned i = 0; i < HASH_LEN; i++) {
        diff |= (uint8_t)(d[i] ^ hash[i]); /* constant time */
    }
    if (diff) {
        locked_until = now + LOCK_US;
        ESP_LOGW(TAG, "wrong password");
        return false;
    }
    return true;
}

bool auth_set(const char *pw)
{
    nvs_handle_t h;
    size_t n = strlen(pw);
    uint8_t s[SALT_LEN], d[HASH_LEN];
    bool ok;

    if (n && (n < AUTH_MIN_LEN || n > AUTH_MAX_LEN)) {
        return false;
    }
    if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) {
        return false;
    }
    if (!n) {
        ok = nvs_erase_all(h) == ESP_OK && nvs_commit(h) == ESP_OK;
        if (ok) {
            enabled = false;
        }
    } else {
        esp_fill_random(s, sizeof s);
        digest(s, pw, d);
        ok = nvs_set_blob(h, "salt", s, sizeof s) == ESP_OK &&
             nvs_set_blob(h, "hash", d, sizeof d) == ESP_OK && nvs_commit(h) == ESP_OK;
        if (ok) {
            memcpy(salt, s, sizeof salt);
            memcpy(hash, d, sizeof hash);
            enabled = true;
        }
    }
    nvs_close(h);
    ESP_LOGI(TAG, "control password %s", !ok ? "not saved" : n ? "set" : "removed");
    return ok;
}
