/* mDNS: the bridge announces itself as klimadan-nordic-10c.local and as a _klimadan-n10c._tcp
 * service, so Home Assistant finds it (README.md, Home Assistant integration). */
#ifndef DISCOVERY_H
#define DISCOVERY_H

/* After wifi_start(). The bridge works without it: a failure is only logged. */
void discovery_start(void);
/* The Wi-Fi station MAC, "aa:bb:cc:dd:ee:ff": the bridge's stable id. */
const char *discovery_mac(void);

#endif
