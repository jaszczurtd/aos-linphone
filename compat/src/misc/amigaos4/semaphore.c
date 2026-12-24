/*
 * POSIX semaphores (semaphore.h) on a mutex and a condition variable: the
 * pthreads of the AmigaOS 4 SDK have none.
 */
#include <errno.h>
#include <semaphore.h>

/* The pthread functions return their error, the semaphore ones set errno. */
static int result(int error) {
    if (error != 0) {
        errno = error;
        return -1;
    }
    return 0;
}

int sem_init(sem_t *sem, int pshared, unsigned int value) {
    if (value > SEM_VALUE_MAX) {
        return result(EINVAL);
    }
    if (pshared != 0) {
        return result(ENOSYS);
    }
    int error = pthread_mutex_init(&sem->lock, NULL);
    if (error == 0) {
        error = pthread_cond_init(&sem->posted, NULL);
        if (error != 0) {
            pthread_mutex_destroy(&sem->lock);
        }
    }
    sem->value = value;
    return result(error);
}

int sem_destroy(sem_t *sem) {
    int error = pthread_cond_destroy(&sem->posted);
    if (error == 0) {
        error = pthread_mutex_destroy(&sem->lock);
    }
    return result(error);
}

static void unlock(void *lock) {
    pthread_mutex_unlock(lock);
}

int sem_wait(sem_t *sem) {
    int error = pthread_mutex_lock(&sem->lock);
    if (error != 0) {
        return result(error);
    }
    /* A thread cancelled in pthread_cond_wait() holds the mutex again. */
    pthread_cleanup_push(unlock, &sem->lock);
    while (sem->value == 0 && error == 0) {
        error = pthread_cond_wait(&sem->posted, &sem->lock);
    }
    if (error == 0) {
        --sem->value;
    }
    pthread_cleanup_pop(1);
    return result(error);
}

int sem_post(sem_t *sem) {
    int error = pthread_mutex_lock(&sem->lock);
    if (error != 0) {
        return result(error);
    }
    if (sem->value == SEM_VALUE_MAX) {
        error = EOVERFLOW;
    } else {
        ++sem->value;
        error = pthread_cond_signal(&sem->posted);
    }
    pthread_mutex_unlock(&sem->lock);
    return result(error);
}
