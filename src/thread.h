/* Threads, a lock and a condition, on POSIX (Linux, macOS, QNX) and
 * Windows. */
#ifndef CS_THREAD_H
#define CS_THREAD_H

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
typedef HANDLE cs_thread;
typedef CRITICAL_SECTION cs_mutex;
typedef CONDITION_VARIABLE cs_condvar;
#else
#include <pthread.h>
typedef pthread_t cs_thread;
typedef pthread_mutex_t cs_mutex;
typedef pthread_cond_t cs_condvar;
#endif

int cs_thread_start(cs_thread *t, void *(*fn)(void *), void *arg);
void cs_thread_join(cs_thread t);
void cs_mutex_init(cs_mutex *m);
void cs_mutex_lock(cs_mutex *m);
void cs_mutex_unlock(cs_mutex *m);
void cs_cond_init(cs_condvar *c);
void cs_cond_signal(cs_condvar *c);
/* Waits at most `seconds`; the mutex is held again on return. */
void cs_cond_wait(cs_condvar *c, cs_mutex *m, double seconds);

#endif
