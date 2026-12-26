#include <stdio.h>
#include <monitor.h>
#include <kmalloc.h>
#include <assert.h>


// Initialize monitor.
void     
monitor_init (monitor_t * mtp, size_t num_cv) {
    int i;
    assert(num_cv>0);
    mtp->next_count = 0;
    mtp->cv = NULL;
    sem_init(&(mtp->mutex), 1); //unlocked
    sem_init(&(mtp->next), 0);
    mtp->cv =(condvar_t *) kmalloc(sizeof(condvar_t)*num_cv);
    assert(mtp->cv!=NULL);
    for(i=0; i<num_cv; i++){
        mtp->cv[i].count=0;
        sem_init(&(mtp->cv[i].sem),0);
        mtp->cv[i].owner=mtp;
    }
}

// Free monitor.
void
monitor_free (monitor_t * mtp, size_t num_cv) {
    kfree(mtp->cv);
}

//lab7 function1 2411326
void cond_wait(condvar_t *cv) {
    monitor_t *mtp = cv->owner;

    // Register before handing the monitor to a signaler or a new entrant.
    cv->count++;
    if (mtp->next_count > 0) {
        up(&mtp->next);
    } else {
        up(&mtp->mutex);
    }
    down(&cv->sem);
    cv->count--;
}

void cond_signal(condvar_t *cv) {
    if (cv->count == 0) {
        return;
    }
    monitor_t *mtp = cv->owner;

    // The waiter takes ownership directly. Keep the ordinary entry closed.
    mtp->next_count++;
    up(&cv->sem);
    down(&mtp->next);
    mtp->next_count--;
}
