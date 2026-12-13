#include "kl_logring.h"

#include <string.h>

void kl_logring_init(struct kl_logring *l)
{
    memset(l, 0, sizeof *l);
    l->next_seq = 1; /* 0 means "nothing seen" to readers */
}

void kl_logring_add(struct kl_logring *l, enum kl_src src, const uint8_t *d, size_t n, bool ok,
                    uint64_t t_us)
{
    struct kl_logrec *r = &l->r[l->next_seq % KL_LOGRING_N];
    size_t k = n < KL_LOGREC_BYTES ? n : KL_LOGREC_BYTES;

    r->seq = l->next_seq++;
    r->t_us = t_us;
    r->src = (uint8_t)src;
    r->ok = ok;
    r->n = (uint16_t)(n > UINT16_MAX ? UINT16_MAX : n);
    memcpy(r->d, d, k);
}

uint32_t kl_logring_first(const struct kl_logring *l)
{
    return l->next_seq > KL_LOGRING_N ? l->next_seq - KL_LOGRING_N : 1;
}

const struct kl_logrec *kl_logring_get(const struct kl_logring *l, uint32_t seq)
{
    const struct kl_logrec *r;

    if (seq == 0 || seq >= l->next_seq || seq < kl_logring_first(l)) {
        return NULL;
    }
    r = &l->r[seq % KL_LOGRING_N];
    return r->seq == seq ? r : NULL;
}
