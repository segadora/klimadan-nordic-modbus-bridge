/* Host simulation of the display bus, for testing kl_bus against the timing in
 * klimadan-firmware docs/rs485_protocol.md §3, §4 and §6:
 *
 *   TFT    master. Sends one request; on a valid reply sends the ACK at once, then waits
 *          out its 107 ms reply timeout (the board never answers the ACK) and polls
 *          again. Any 'T' frame that arrives while it waits is processed and ACKed too.
 *          Round robin as in §4 (13 slots). Optional start-up bulk read 's' 0..0xAD,
 *          where the next request follows the ACK at once (§3 fast path).
 *   board  answers every request except the ACK after 10 ms.
 *   wire   bytes take 87 us (115200 8N1). In bypass mode all parties share one wire and
 *          overlapping transmissions are counted as collisions and corrupted. In bridge
 *          mode the TFT + U1 and the board + U2 are two separate wires.
 *
 * The bridge (struct kl_bus) is the device under test, on ports U1 and U2. */
#ifndef SIM_H
#define SIM_H

#include <stdbool.h>
#include <stdint.h>

#include "kl_bus.h"

#define SIM_BYTE_US    87u
#define SIM_STEP_US    50u
#define SIM_REPLY_US   10000u
/* the board answers frames from the bridge (2 ms after the ACK) much later than the
 * TFT's: 38-45 ms measured (rs485_protocol.md §6 item 7); the worst case is used */
#define SIM_ESP_REPLY_US 45000u
/* 'G' 18 replies: 77-96 ms to the bridge (worst case used), and sometimes ~120 ms
 * late — past the bridge's 100 ms deadline (docs §5 'G'). g18_late models the late
 * case: the board answers every 'G' 18 after SIM_G18_LATE_US. */
#define SIM_G18_REPLY_US 96000u
#define SIM_G18_LATE_US 130000u
#define SIM_TFT_TO_US  107000u
#define SIM_MAX_TX     32u

struct sim_board {
    struct kl_setting set[KL_SETTINGS];   /* seen_us unused */
    uint16_t temp[10], refrig[17];
    uint32_t alarm_words[6], status10[12], counters[20];
    uint8_t op_status;
    struct kl_log_entry log[KL_LOG];
    uint32_t calendar[KL_CALENDARS]; /* 'D' 64/65, bits 0..23 = hours */
    uint16_t g18[KL_G18];   /* 'G' 18 r read-outs */
    bool g18_busy;          /* ignore 'G' 18 for 400 ms of every 2 s, as the board does */
    unsigned g18_late_every;/* every Nth 'G' 18 request answered ~120 ms late (0: never) */
    unsigned g18_requests;
    uint32_t g18_latency_us;/* every 'G' 18 answered after this long, and a request that
                               arrives while one is being worked on is dropped, as
                               measured on the PCB 2026-12-10 (0: off) */
    unsigned g18_dropped;
    bool cal_no_data;       /* answer 'D' 64 with index 99 ("no data") */
    bool mute;              /* stop answering (fail-safe test) */
    uint32_t requests, writes, cal_writes;
    uint8_t last_x[8];      /* last 'X' payload the board was handed (forwarded) */
    uint8_t last_x_len;
};

struct sim_tft {
    int state;
    uint64_t deadline;
    uint8_t rr;             /* 1..13 */
    uint8_t c_idx, a_page, b_page, d_idx, o_idx, c10_idx, o10_idx;
    bool bulk;              /* running the 's' start-up read */
    uint8_t bulk_idx;
    uint8_t last_reply_cmd;
    uint8_t set_v[KL_SETTINGS]; /* the TFT's copy of the settings */
    /* calendars, modelled on the vendor TFT as the spec reads (docs §5 'D'): every
     * 'D' 64 reply is stored, and every 'D' 65 reply, asked for or not, copies the
     * TFT's own edit buffer into its copy and advances its write day */
    uint32_t cal[KL_CALENDARS], cal_buf[7];
    uint8_t cal_wcal, cal_wday;  /* calendar 1..3 and day of the TFT's write */
    uint32_t cal65;              /* 'D' 65 replies seen */
    uint32_t requests, replies, timeouts, foreign; /* foreign: replies it did not ask for */
};

struct sim_tx {
    bool used, corrupt;
    int seg, sender;
    uint64_t start;
    uint16_t n, done;
    uint8_t d[KL_FRAME_MAX];
};

struct sim {
    uint64_t now;
    bool bridge_relays;
    struct sim_board board;
    struct sim_tft tft;
    struct kl_parser tft_ps, board_ps;
    struct sim_tx tx[SIM_MAX_TX];
    uint64_t board_reply_at;
    uint8_t board_reply[KL_FRAME_MAX];
    uint16_t board_reply_n;
    /* the real board answers a 'G' 18 request ~120 ms late even after newer requests
     * (docs §5 'G', 2026-11-14): the late reply travels in its own slot */
    uint64_t g18_reply_at;
    uint8_t g18_reply[KL_FRAME_MAX];
    uint16_t g18_reply_n;
    uint64_t esp_sent_at;   /* when the bridge last sent one of its own frames */

    /* the device under test */
    struct kl_model m;
    struct kl_bus bus;

    /* what the bridge reported */
    uint32_t collisions, esp_frames, esp_frames_in_bulk, mode_changes;
    unsigned last_job_result; int last_job_value; uint32_t last_job_id, jobs_done;
    enum kl_mode last_mode;
};

void sim_init(struct sim *s, bool tft_bulk_read);
void sim_run(struct sim *s, uint64_t us);
/* Run until the job with this id finished or `max_us` passed; returns true if done. */
bool sim_run_job(struct sim *s, uint32_t id, uint64_t max_us);

#endif
