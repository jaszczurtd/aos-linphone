/*
 * semaphore.h - unnamed POSIX semaphores between the threads of a program,
 * for AmigaOS 4, whose pthreads have none (libvpx uses them). libaoscompat
 * implements them with a mutex and a condition variable. The other systems
 * have a header of their own.
 */
#ifndef __amigaos4__
#include_next <semaphore.h>
#else

#ifndef AOS_SEMAPHORE_H
#define AOS_SEMAPHORE_H

#include <pthread.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SEM_VALUE_MAX 0x7fffffff

typedef struct {
    pthread_mutex_t lock;
    pthread_cond_t posted;
    unsigned int value;
} sem_t;

/**
 * @brief Prepares a semaphore with the given value.
 * @return 0, or -1 with errno EINVAL (value above SEM_VALUE_MAX), ENOSYS
 *         (@p pshared is not 0) or the error of the pthreads.
 */
int sem_init(sem_t *sem, int pshared, unsigned int value);

/**
 * @brief Releases a semaphore that no thread uses any more, not even in a
 *        sem_post() that has yet to return.
 */
int sem_destroy(sem_t *sem);

/** @brief Waits until the value is above 0 and takes 1 from it. */
int sem_wait(sem_t *sem);

/**
 * @brief Adds 1 to the value and wakes one waiting thread.
 * @return 0, or -1 with errno EOVERFLOW at SEM_VALUE_MAX.
 */
int sem_post(sem_t *sem);

#ifdef __cplusplus
}
#endif

#endif /* AOS_SEMAPHORE_H */

#endif /* __amigaos4__ */
