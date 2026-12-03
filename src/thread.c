#define _POSIX_C_SOURCE 200809L
#include "thread.h"

#include <stdlib.h>

#ifdef _WIN32

typedef struct {
    void *(*fn)(void *);
    void *arg;
} start_args;

static DWORD WINAPI trampoline(LPVOID p) {
    start_args a = *(start_args *)p;
    free(p);
    a.fn(a.arg);
    return 0;
}

int cs_thread_start(cs_thread *t, void *(*fn)(void *), void *arg) {
    start_args *a = malloc(sizeof *a);
    if (!a) return -1;
    a->fn = fn;
    a->arg = arg;
    *t = CreateThread(NULL, 0, trampoline, a, 0, NULL);
    if (!*t) {
        free(a);
        return -1;
    }
    return 0;
}

void cs_thread_join(cs_thread t) {
    WaitForSingleObject(t, INFINITE);
    CloseHandle(t);
}

void cs_mutex_init(cs_mutex *m) { InitializeCriticalSection(m); }
void cs_mutex_lock(cs_mutex *m) { EnterCriticalSection(m); }
void cs_mutex_unlock(cs_mutex *m) { LeaveCriticalSection(m); }
void cs_cond_init(cs_condvar *c) { InitializeConditionVariable(c); }
void cs_cond_signal(cs_condvar *c) { WakeAllConditionVariable(c); }
void cs_cond_wait(cs_condvar *c, cs_mutex *m, double seconds) {
    SleepConditionVariableCS(c, m, (DWORD)(seconds * 1000.0 + 0.5));
}

#else

#include <time.h>

int cs_thread_start(cs_thread *t, void *(*fn)(void *), void *arg) { return pthread_create(t, NULL, fn, arg) == 0 ? 0 : -1; }
void cs_thread_join(cs_thread t) { pthread_join(t, NULL); }
void cs_mutex_init(cs_mutex *m) { pthread_mutex_init(m, NULL); }
void cs_mutex_lock(cs_mutex *m) { pthread_mutex_lock(m); }
void cs_mutex_unlock(cs_mutex *m) { pthread_mutex_unlock(m); }
void cs_cond_init(cs_condvar *c) { pthread_cond_init(c, NULL); }
void cs_cond_signal(cs_condvar *c) { pthread_cond_broadcast(c); }
void cs_cond_wait(cs_condvar *c, cs_mutex *m, double seconds) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    long long ns = (long long)ts.tv_nsec + (long long)(seconds * 1e9);
    ts.tv_sec += (time_t)(ns / 1000000000LL);
    ts.tv_nsec = (long)(ns % 1000000000LL);
    pthread_cond_timedwait(c, m, &ts);
}

#endif
