/* JSON for the HTTP API and the WebSocket (firmware/API.md).
 *
 * Scaling (klimadan-firmware docs/analysis/cloud.md §1.2-1.4, variables.csv):
 *   temp[i]           tenths, bit 15 = negative (-(0xFFFF - raw))
 *   refrig[0..2]      hundredths, same sign rule (the display tests bit 15)
 *   refrig[3,4]       bar x0.01 (which is low/high pressure is not documented)
 *   refrig[5,6]       COP / SCOP x1000
 *   refrig[7]         heat output in W, published in kW
 *   status10[0]       tap water temperature x0.1
 *   status10[1]       desired flow temperature x0.1
 *   status10[2]       Behov (demand) x0.1, signed, see kl_demand()
 *   pwm[i]            12-bit, published in % (v * 100 / 4095)
 * A value whose frame was never received is null. */
#ifndef KL_JSON_H
#define KL_JSON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "kl_bus.h"
#include "kl_model.h"

/* JSON writer into a fixed buffer. With a flush callback the buffer is emptied when it
 * fills (for chunked HTTP responses); without one, overflow sets err. */
struct kl_jw {
    char *buf;
    size_t cap, len;
    bool err;
    uint32_t commas; /* bit d: a value was written at depth d, the next needs a comma */
    uint8_t depth;
    void (*flush)(void *ctx, const char *d, size_t n);
    void *fctx;
};

void kl_jw_init(struct kl_jw *w, char *buf, size_t cap,
                void (*flush)(void *ctx, const char *d, size_t n), void *fctx);
/* Flush what is left (with a callback) or NUL-terminate; returns the length written
 * to buf (0 on overflow without a callback). */
size_t kl_jw_end(struct kl_jw *w);
void kl_jw_raw(struct kl_jw *w, const char *s);
void kl_jw_obj(struct kl_jw *w, const char *key);  /* key NULL inside arrays / at top */
void kl_jw_obj_end(struct kl_jw *w);
void kl_jw_arr(struct kl_jw *w, const char *key);
void kl_jw_arr_end(struct kl_jw *w);
void kl_jw_int(struct kl_jw *w, const char *key, long v);
void kl_jw_uint(struct kl_jw *w, const char *key, unsigned long v);
void kl_jw_fixed(struct kl_jw *w, const char *key, long v, unsigned decimals); /* v / 10^d */
void kl_jw_bool(struct kl_jw *w, const char *key, bool v);
void kl_jw_null(struct kl_jw *w, const char *key);
void kl_jw_str(struct kl_jw *w, const char *key, const char *s);

/* Bridge-side state that is not in the model. */
struct kl_ext {
    uint64_t now_us;
    bool sg1, sg2;
    bool wifi_ap;          /* running the set-up access point */
    int rssi;
    const char *fw_version;
    const char *board;     /* "pcb" or "lilygo" (firmware/README.md, Boards) */
    const char *mac;       /* Wi-Fi station MAC, "aa:bb:cc:dd:ee:ff": the bridge's id */
};

void kl_json_state(struct kl_jw *w, const struct kl_model *m, const struct kl_bus *b,
                   const struct kl_ext *x);
void kl_json_settings(struct kl_jw *w, const struct kl_model *m, uint64_t now_us);
void kl_json_alarmlog(struct kl_jw *w, const struct kl_model *m, bool fetching);

/* One frame for the bus log: {"t":"frame","ms":..,"src":"tft|board|esp","ok":1,"hex":".."} */
void kl_json_frame(struct kl_jw *w, uint64_t t_us, enum kl_src src, const uint8_t *raw,
                   size_t n, bool ok);

#endif
