/* Wi-Fi: station with credentials from NVS. Without credentials, or when the station
 * has not connected within 30 s, an open access point "klimadan-nordic-modbus-bridge" (192.168.4.1)
 * runs as well, so the set-up page is reachable. Credentials come from POST /api/wifi. */
#ifndef WIFI_H
#define WIFI_H

#include <stdbool.h>

void wifi_start(void);
void sntp_start(void);
bool wifi_ap_active(void);
int wifi_rssi(void);           /* 0 when not connected */
bool wifi_save(const char *ssid, const char *pass); /* stores; caller restarts */

#endif
