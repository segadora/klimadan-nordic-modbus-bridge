/* Board layer. board.c: bridge PCB v0.2/v0.3 pin map (hardware/bridge/DESIGN.md §5), the
 * PIN_* below. board_lilygo.c: LilyGO T-CAN485, its own pins; one RS485 port
 * (KL_PORT_TFT, bypass only) and no relays, so board_relay() does nothing there. */
#ifndef BOARD_H
#define BOARD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "kl_bus.h"

#define PIN_U1_RX   18
#define PIN_U1_TX   19
#define PIN_U1_DE   21   /* DE and /RE tied: no echo of our own frames */
#define PIN_U2_RX   22
#define PIN_U2_TX   23
#define PIN_U2_DE   4
#define PIN_BYPASS  25   /* K1/K2 on = bridge mode; off (power-up) = bypass */
#define PIN_SG1     26   /* K3 */
#define PIN_SG2     27   /* K4 */

void board_init(void);
void board_send(enum kl_port port, const uint8_t *d, size_t n);
/* Read what has arrived; waits up to wait_ms on U1. Returns bytes read. */
int board_read(enum kl_port port, uint8_t *buf, size_t cap, uint32_t wait_ms);
void board_relay(int pin, bool on);

#endif
