/* Optional password for the bridge's control endpoints (API.md, "Password").
 *
 * Off until the owner sets one. Stored in NVS (namespace "auth") as a random salt and
 * SHA-256(salt || password), never in clear. Erasing the flash (the browser flasher's
 * erase) removes it, together with the Wi-Fi setup. */
#ifndef AUTH_H
#define AUTH_H

#include <stdbool.h>

#define AUTH_MIN_LEN 6u
#define AUTH_MAX_LEN 63u

void auth_init(void);   /* after nvs_flash_init */
bool auth_enabled(void);
/* true if no password is set or pw matches. A wrong password blocks every check for
 * one second (one guess per second). Called from the HTTP task only. */
bool auth_check(const char *pw);
/* pw "" removes the password; otherwise AUTH_MIN_LEN..AUTH_MAX_LEN bytes. */
bool auth_set(const char *pw);

#endif
