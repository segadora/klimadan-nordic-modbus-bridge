/* The last frames on the bus, for the log dialog. Each record has a sequence number,
 * so a reader (a WebSocket client, /api/log) can ask for everything after the last
 * one it saw. Frames longer than KL_LOGREC_BYTES are cut (n keeps the real length);
 * on this bus the longest frame seen in normal operation is 17 bytes. */
#ifndef KL_LOGRING_H
#define KL_LOGRING_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "kl_bus.h"

#define KL_LOGREC_BYTES 40u
#define KL_LOGRING_N    512u

struct kl_logrec {
    uint32_t seq;
    uint64_t t_us;
    uint8_t src;   /* enum kl_src */
    bool ok;
    uint16_t n;    /* real frame length */
    uint8_t d[KL_LOGREC_BYTES];
};

struct kl_logring {
    struct kl_logrec r[KL_LOGRING_N];
    uint32_t next_seq;  /* seq of the next record; records next_seq - N .. next_seq-1 exist */
};

void kl_logring_init(struct kl_logring *l);
void kl_logring_add(struct kl_logring *l, enum kl_src src, const uint8_t *d, size_t n, bool ok,
                    uint64_t t_us);
/* The record with sequence number seq, or NULL if it was overwritten or not written yet. */
const struct kl_logrec *kl_logring_get(const struct kl_logring *l, uint32_t seq);
/* The oldest sequence number still held. */
uint32_t kl_logring_first(const struct kl_logring *l);

#endif
