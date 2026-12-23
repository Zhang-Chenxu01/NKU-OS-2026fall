#include <challenge_sched.h>
#include <challenge_sched_common.h>

#ifndef LAB6_LOTTERY_SEED
#define LAB6_LOTTERY_SEED 1ULL
#endif

// The single run queue draws from its own stream, independent of user rand().
static uint64_t lottery_state;

void
lottery_set_seed(uint64_t seed) {
    lottery_state = seed;
}

static void
lottery_init(struct run_queue *rq) {
    c1_list_init(rq);
    lottery_set_seed(LAB6_LOTTERY_SEED);
}

// SplitMix64 produces a full-width value even when the initial seed is zero.
static uint64_t
lottery_random(void) {
    lottery_state += 0x9e3779b97f4a7c15ULL;
    uint64_t value = lottery_state;
    value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ULL;
    value = (value ^ (value >> 27)) * 0x94d049bb133111ebULL;
    return value ^ (value >> 31);
}

static struct proc_struct *
lottery_pick_next(struct run_queue *rq) {
    if (list_empty(&rq->run_list)) {
        return NULL;
    }
    // MAX_PROCESS (4096) times the largest uint32_t weight fits in 44 bits.
    uint64_t total = 0;
    list_entry_t *head = &rq->run_list;
    for (list_entry_t *le = list_next(head); le != head; le = list_next(le)) {
        total += c1_priority(le2proc(le, run_link));
    }

    // Reject the first 2^64 mod total values to give each ticket equal odds.
    uint64_t threshold = -total % total;
    uint64_t draw;
    do {
        draw = lottery_random();
    } while (draw < threshold);

    uint64_t ticket = draw % total;
    for (list_entry_t *le = list_next(head); le != head; le = list_next(le)) {
        struct proc_struct *proc = le2proc(le, run_link);
        uint32_t weight = c1_priority(proc);
        if (ticket < weight) {
            return proc;
        }
        ticket -= weight;
    }
    panic("lottery ticket outside the run queue");
}

struct sched_class lottery_sched_class = {
    .name = "lottery_scheduler",
    .init = lottery_init,
    .enqueue = c1_slice_enqueue,
    .dequeue = c1_list_dequeue,
    .pick_next = lottery_pick_next,
    .proc_tick = c1_slice_tick,
};
