/* State shared between the bus task and the web server. Everything in `app` is
 * protected by app_lock()/app_unlock(). */
#ifndef APP_H
#define APP_H

#include <stdbool.h>
#include <stdint.h>

#include "kl_bus.h"
#include "kl_json.h"
#include "kl_logring.h"
#include "kl_model.h"

#define APP_RESULTS 16u

struct app_result {
    uint32_t id;
    uint8_t type, a, v;
    uint8_t result;   /* enum kl_job_result */
    int value;
    uint64_t t_us;
};

struct app {
    struct kl_model m;
    struct kl_bus bus;
    struct kl_logring log;
    bool sg1, sg2;
    /* last finished jobs, newest at results[(n_results - 1) % APP_RESULTS] */
    struct app_result results[APP_RESULTS];
    uint32_t n_results;
    /* set by the bus task, cleared by the web server when it pushed an update */
    bool dirty_settings, dirty_log;
    const char *mode_why;
};

extern struct app app;

void app_lock(void);
void app_unlock(void);
void app_set_sg(int which, bool on); /* 1 or 2; call with the lock held */
void app_fill_ext(struct kl_ext *x);  /* call with the lock held */

#endif
