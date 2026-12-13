/* Minimal reader for the small flat JSON objects the API accepts as request bodies,
 * e.g. {"i":13,"v":55}, {"sg1":true}, {"mode":"bridge"}, {"ssid":"x","pass":"y"}.
 * Only top-level keys; nested values are skipped. No allocation. */
#ifndef KL_JPARSE_H
#define KL_JPARSE_H

#include <stdbool.h>
#include <stddef.h>

/* Each returns true if key exists with a value of that type. */
bool kl_jp_int(const char *json, const char *key, long *out);
bool kl_jp_bool(const char *json, const char *key, bool *out);
/* Unescapes \" \\ \/ \n \t; fails if the result does not fit (cap includes the NUL). */
bool kl_jp_str(const char *json, const char *key, char *out, size_t cap);

#endif
