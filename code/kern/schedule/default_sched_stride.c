#include <defs.h>
#include <list.h>
#include <proc.h>
#include <assert.h>
#include <default_sched.h>
#include <stdio.h>

//lab6 function3 2413042

/*
 * Stride Scheduling
 *
 * Each runnable process carries a pass value
 *
 *     pass = BIG_STRIDE / priority
 *
 * and a virtual-time counter
 *
 *     stride += pass            (when the process is picked)
 *
 * The scheduler always runs the runnable process with the smallest stride, so
 * a process of priority p is picked roughly p times as often as one of
 * priority 1, i.e. CPU time is shared in proportion to the priorities.
 *
 * stride is a 32-bit unsigned counter, so it wraps around.  We never compare
 * two strides directly; we compare the signed difference instead.  For any two
 * runnable processes the spread |stride_a - stride_b| never exceeds the largest
 * pass value (<= BIG_STRIDE), so (int32_t)(a - b) is always in
 * [-BIG_STRIDE, BIG_STRIDE] and keeps its mathematical sign even after a wrap.
 */
#define BIG_STRIDE 0x7FFFFFFF

static int
proc_stride_comp_f(void *a, void *b) {
    struct proc_struct *p = le2proc(a, lab6_run_pool);
    struct proc_struct *q = le2proc(b, lab6_run_pool);

    // Signed difference: a plain '<' on the wrapped uint32 values would send a
    // just-wrapped stride to the back of the skew heap.
    int32_t delta = (int32_t)(p->lab6_stride - q->lab6_stride);
    if (delta > 0) {
        return 1;
    } else if (delta == 0) {
        return 0;
    }
    return -1;
}

static uint32_t
stride_pass(struct proc_struct *proc) {
    uint32_t priority = proc->lab6_priority;
    if (priority == 0) {
        // lab6_set_priority() already normalizes 0 to 1; repeat it here so the
        // division can never fault even if a caller bypasses that interface.
        priority = 1;
    }
    return BIG_STRIDE / priority;
}

static void
stride_init(struct run_queue *rq) {
    list_init(&rq->run_list);
    rq->lab6_run_pool = NULL;
    rq->proc_num = 0;
    // The framework sets this too; the scheduler class keeps the invariant so
    // that a caller-initialized queue (e.g. the lab6 self-test) is valid.
    rq->max_time_slice = MAX_TIME_SLICE;
}

static void
stride_enqueue(struct run_queue *rq, struct proc_struct *proc) {
    assert(proc->rq == NULL);

    if (proc->time_slice <= 0 || proc->time_slice > rq->max_time_slice) {
        proc->time_slice = rq->max_time_slice;
    }

    // The skew heap is ordered by stride, so this is the only place where the
    // run queue structure is rebuilt on insert.
    rq->lab6_run_pool = skew_heap_insert(rq->lab6_run_pool,
                                         &(proc->lab6_run_pool),
                                         proc_stride_comp_f);

    proc->rq = rq;
    rq->proc_num++;
}

static void
stride_dequeue(struct run_queue *rq, struct proc_struct *proc) {
    assert(proc->rq == rq);
    assert(rq->proc_num > 0);

    rq->lab6_run_pool = skew_heap_remove(rq->lab6_run_pool,
                                         &(proc->lab6_run_pool),
                                         proc_stride_comp_f);

    proc->rq = NULL;
    rq->proc_num--;
}

static struct proc_struct *
stride_pick_next(struct run_queue *rq) {
    if (rq->lab6_run_pool == NULL) {
        return NULL;
    }

    struct proc_struct *proc = le2proc(rq->lab6_run_pool, lab6_run_pool);

    // Charge the slice the process is about to run before it leaves the heap,
    // so the next pick_next() already sees the updated stride.  The caller
    // (schedule()) dequeues the process afterwards; removing a node does not
    // depend on the heap order, so the early update is safe.
    proc->lab6_stride += stride_pass(proc);

    return proc;
}

static void
stride_proc_tick(struct run_queue *rq, struct proc_struct *proc) {
    if (proc->time_slice > 0) {
        proc->time_slice--;
    }
    if (proc->time_slice == 0) {
        proc->need_resched = 1;
    }
}

struct sched_class stride_sched_class = {
    .name = "stride_scheduler",
    .init = stride_init,
    .enqueue = stride_enqueue,
    .dequeue = stride_dequeue,
    .pick_next = stride_pick_next,
    .proc_tick = stride_proc_tick,
};
