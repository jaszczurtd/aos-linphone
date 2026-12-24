/*
 * Unnamed POSIX semaphores (semaphore.h) as libvpx uses them: a value set
 * at the start, waits that block until a post, and two threads that hand
 * work to each other. libaoscompat implements them on AmigaOS 4 only; the
 * other systems run the test on their own.
 */
#include "aos_test.h"

#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <semaphore.h>

#define ROUNDS 500

static sem_t work, done;
static volatile int produced;
static int mismatches;

static void *worker(void *arg) {
    (void)arg;
    for (int i = 1; i <= ROUNDS; ++i) {
        sem_wait(&work);
        if (produced != i) {
            ++mismatches;
        }
        sem_post(&done);
    }
    return NULL;
}

static void *post_later(void *arg) {
    aos_test_sleep_ms(200);
    sem_post(arg);
    return NULL;
}

static int init_semaphore(sem_t *sem, unsigned int value) {
    int rc = sem_init(sem, 0, value);
    AOS_CHECK(rc == 0, "sem_init");
    return rc == 0;
}

static void check_free_waits(sem_t *sem) {
    long start = aos_test_now_ms();
    int rc = sem_wait(sem) | sem_wait(sem);
    AOS_CHECK(rc == 0 && aos_test_now_ms() - start < 100, "two waits on the value 2 pass at once");
}

static void check_blocking_wait(sem_t *sem) {
    pthread_t thread;
    long start = aos_test_now_ms();
    if (pthread_create(&thread, NULL, post_later, sem) != 0) {
        AOS_CHECK(0, "a thread that posts after 200 ms");
        return;
    }
    int rc = sem_wait(sem);
    AOS_CHECK(rc == 0 && aos_test_now_ms() - start >= 150, "the third wait blocks until the post");
    pthread_join(thread, NULL);
}

static void check_limits(void) {
    sem_t sem;
    errno = 0;
    int rc = sem_init(&sem, 0, (unsigned int)SEM_VALUE_MAX + 1u);
    AOS_CHECK(rc == -1 && errno == EINVAL, "a value above SEM_VALUE_MAX fails with EINVAL");
    if (!init_semaphore(&sem, SEM_VALUE_MAX)) {
        return;
    }
    errno = 0;
    rc = sem_post(&sem);
    AOS_CHECK(rc == -1 && errno == EOVERFLOW, "a post at SEM_VALUE_MAX fails with EOVERFLOW");
    sem_destroy(&sem);
}

/* Only for the semaphores of libaoscompat, whose mutex the test looks at:
   a blocked mutex would hang the next call. */
#ifdef AOS_SEMAPHORE_H
static void *wait_once(void *arg) {
    sem_wait(arg);
    return NULL;
}

static int is_unlocked(sem_t *sem) {
    if (pthread_mutex_trylock(&sem->lock) != 0) {
        return 0;
    }
    pthread_mutex_unlock(&sem->lock);
    return 1;
}

static void cancel_waiting(pthread_t thread, sem_t *sem) {
    aos_test_sleep_ms(200);
    AOS_CHECK(pthread_cancel(thread) == 0, "pthread_cancel of a waiting thread");
    aos_test_sleep_ms(200);
    int unlocked = is_unlocked(sem);
    AOS_CHECK(unlocked, "a cancelled wait leaves the semaphore unlocked");
    /* The post also ends a wait that the cancellation did not. */
    AOS_CHECK(unlocked && sem_post(sem) == 0, "a post after a cancelled wait");
}

static void check_cancelled_wait(void) {
    sem_t sem;
    pthread_t thread;
    void *status = NULL;
    if (!init_semaphore(&sem, 0)) {
        return;
    }
    int rc = pthread_create(&thread, NULL, wait_once, &sem);
    AOS_CHECK(rc == 0, "a thread to cancel");
    if (rc == 0) {
        cancel_waiting(thread, &sem);
        pthread_join(thread, &status);
        AOS_CHECK(status == (void *)PTHREAD_CANCELED, "the waiting thread was cancelled");
    }
    sem_destroy(&sem);
}
#endif

static void run_worker(void) {
    pthread_t thread;
    if (pthread_create(&thread, NULL, worker, NULL) != 0) {
        AOS_CHECK(0, "a worker thread");
        return;
    }
    for (int i = 1; i <= ROUNDS; ++i) {
        produced = i;
        sem_post(&work);
        sem_wait(&done);
    }
    pthread_join(thread, NULL);
    AOS_CHECK(mismatches == 0, "the worker sees every item in order");
}

static void check_worker(void) {
    if (!init_semaphore(&work, 0)) {
        return;
    }
    if (init_semaphore(&done, 0)) {
        run_worker();
        sem_destroy(&done);
    }
    sem_destroy(&work);
}

static void check_counting(void) {
    sem_t sem;
    if (!init_semaphore(&sem, 2)) {
        return;
    }
    check_free_waits(&sem);
    check_blocking_wait(&sem);
    AOS_CHECK(sem_destroy(&sem) == 0, "sem_destroy");
}

int main(void) {
    check_counting();
    check_limits();
#ifdef AOS_SEMAPHORE_H
    check_cancelled_wait();
#endif
    check_worker();
    return aos_test_result();
}
