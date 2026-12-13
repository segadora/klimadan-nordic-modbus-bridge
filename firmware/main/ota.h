/* Firmware update (OTA): writes an uploaded app image into the spare slot.
 *
 * The HTTP handler in web.c feeds the raw .bin in chunks; nothing is written to the
 * slot the bridge is running from. ota_end() validates the image and only then makes
 * it the boot partition, so a failed or interrupted upload leaves the running firmware
 * in place. The caller restarts the bridge afterwards (web.c).
 *
 * All functions run on the HTTP server task and are not thread-safe: the upload is
 * refused while one is running (ota_busy). */
#ifndef OTA_H
#define OTA_H

#include <stdbool.h>
#include <stddef.h>

/* Begin an upload of `total` bytes. Returns NULL or a static error string:
 * "busy" (one running), "nopart" (no spare slot), "size" (does not fit), "begin". */
const char *ota_begin(size_t total);
/* Write one received chunk. NULL or "nobegin" / "size" / "write". */
const char *ota_write(const void *data, size_t len);
/* Validate the complete image and select it as the boot partition. On success writes
 * its version into `version` (if given). NULL or "nobegin" / "short" / "invalid" /
 * "desc" / "wrong" (another project's app) / "setboot". */
const char *ota_end(char *version, size_t vcap);
/* Discard a partial upload. Safe to call when none is running. */
void ota_abort(void);
/* True while an upload is in progress. */
bool ota_busy(void);

#endif
