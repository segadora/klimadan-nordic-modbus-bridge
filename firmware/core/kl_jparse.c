#include "kl_jparse.h"

#include <string.h>

static const char *ws(const char *s)
{
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') {
        s++;
    }
    return s;
}

/* Skip a string starting at '"'; returns the char after the closing quote or NULL. */
static const char *skip_str(const char *s)
{
    for (s++; *s; s++) {
        if (*s == '\\') {
            if (!*++s) {
                return NULL;
            }
        } else if (*s == '"') {
            return s + 1;
        }
    }
    return NULL;
}

/* Skip any value; returns the char after it (',' or '}' for a scalar) or NULL. */
static const char *skip_val(const char *s)
{
    int depth = 0;

    s = ws(s);
    for (;;) {
        if (!*s) {
            return NULL;
        }
        if (*s == '"') {
            s = skip_str(s);
            if (!s || depth == 0) {
                return s;
            }
            continue;
        }
        if (*s == '{' || *s == '[') {
            depth++;
        } else if (*s == '}' || *s == ']') {
            if (depth == 0) {
                return s; /* end of the enclosing object */
            }
            if (--depth == 0) {
                return s + 1;
            }
        } else if (depth == 0 && *s == ',') {
            return s;
        }
        s++;
    }
}

/* Find the value of a top-level key; returns a pointer to it or NULL. */
static const char *find(const char *json, const char *key)
{
    const char *s = ws(json);
    size_t kl = strlen(key);

    if (*s != '{') {
        return NULL;
    }
    s = ws(s + 1);
    while (*s == '"') {
        const char *k = s + 1, *e = skip_str(s);
        bool match;

        if (!e) {
            return NULL;
        }
        match = (size_t)(e - 1 - k) == kl && strncmp(k, key, kl) == 0;
        s = ws(e);
        if (*s != ':') {
            return NULL;
        }
        s = ws(s + 1);
        if (match) {
            return s;
        }
        s = skip_val(s);
        if (!s) {
            return NULL;
        }
        s = ws(s);
        if (*s != ',') {
            return NULL;
        }
        s = ws(s + 1);
    }
    return NULL;
}

bool kl_jp_int(const char *json, const char *key, long *out)
{
    const char *s = find(json, key);
    long v = 0;
    bool neg = false;
    int digits = 0;

    if (!s) {
        return false;
    }
    if (*s == '-') {
        neg = true;
        s++;
    }
    while (*s >= '0' && *s <= '9') {
        if (v > 100000000L) {
            return false;
        }
        v = v * 10 + (*s++ - '0');
        digits++;
    }
    if (!digits || *s == '.' || *s == 'e' || *s == 'E') {
        return false; /* integers only */
    }
    *out = neg ? -v : v;
    return true;
}

bool kl_jp_bool(const char *json, const char *key, bool *out)
{
    const char *s = find(json, key);

    if (s && strncmp(s, "true", 4) == 0) {
        *out = true;
        return true;
    }
    if (s && strncmp(s, "false", 5) == 0) {
        *out = false;
        return true;
    }
    return false;
}

/* four hex digits at s, -1 if not */
static long hex4(const char *s)
{
    long v = 0;

    for (int i = 0; i < 4; i++) {
        char c = s[i];
        int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 :
                c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (d < 0) {
            return -1;
        }
        v = v * 16 + d;
    }
    return v;
}

/* UTF-8 of code point cp into u, returns the length */
static size_t utf8(unsigned long cp, char u[4])
{
    if (cp < 0x80) {
        u[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800) {
        u[0] = (char)(0xC0 | (cp >> 6));
        u[1] = (char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        u[0] = (char)(0xE0 | (cp >> 12));
        u[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        u[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    u[0] = (char)(0xF0 | (cp >> 18));
    u[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    u[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
    u[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

bool kl_jp_str(const char *json, const char *key, char *out, size_t cap)
{
    const char *s = find(json, key);
    size_t n = 0;

    if (!s || *s != '"' || cap == 0) {
        return false;
    }
    for (s++; *s && *s != '"'; s++) {
        char u[4];
        size_t k = 1;

        u[0] = *s;
        if (*s == '\\') {
            s++;
            switch (*s) {
            case 'n': u[0] = '\n'; break;
            case 't': u[0] = '\t'; break;
            case '"': case '\\': case '/': u[0] = *s; break;
            case 'u': {
                /* \uXXXX as UTF-8 (Python's json.dumps escapes all non-ASCII);
                 * a surrogate pair is one code point; NUL and lone halves fail */
                long cp = hex4(s + 1);

                if (cp <= 0 || (cp >= 0xDC00 && cp <= 0xDFFF)) {
                    return false;
                }
                s += 4;
                if (cp >= 0xD800 && cp <= 0xDBFF) {
                    long lo = s[1] == '\\' && s[2] == 'u' ? hex4(s + 3) : -1;

                    if (lo < 0xDC00 || lo > 0xDFFF) {
                        return false;
                    }
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    s += 6;
                }
                k = utf8((unsigned long)cp, u);
                break;
            }
            default: return false;
            }
        }
        if (n + k >= cap) {
            return false;
        }
        for (size_t i = 0; i < k; i++) {
            out[n++] = u[i];
        }
    }
    if (*s != '"') {
        return false;
    }
    out[n] = '\0';
    return true;
}
