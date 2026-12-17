#pragma once

#include <windows.h>
#include <errno.h>
#include <stdlib.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef CLOCK_MONOTONIC
#define CLOCK_MONOTONIC 1
#endif
#ifndef CLOCK_REALTIME
#define CLOCK_REALTIME 0
#endif
#ifndef CLOCK_THREAD_CPUTIME_ID
#define CLOCK_THREAD_CPUTIME_ID 3
#endif
static inline int denpocket_clock_gettime(int clk_id, struct timespec* ts) {
    (void)clk_id;
    if (!ts) return -1;
    LARGE_INTEGER freq, cnt;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&cnt);
    ts->tv_sec = (time_t)(cnt.QuadPart / freq.QuadPart);
    ts->tv_nsec = (long)(((cnt.QuadPart % freq.QuadPart) * 1000000000LL) / freq.QuadPart);
    return 0;
}
#ifndef clock_gettime
#define clock_gettime denpocket_clock_gettime
#endif

typedef HANDLE pthread_t;
typedef void pthread_attr_t;
typedef SRWLOCK pthread_mutex_t;
typedef void pthread_mutexattr_t;
typedef CONDITION_VARIABLE pthread_cond_t;
typedef void pthread_condattr_t;

#define PTHREAD_MUTEX_INITIALIZER SRWLOCK_INIT
#define PTHREAD_COND_INITIALIZER CONDITION_VARIABLE_INIT

typedef struct {
    void* (*start)(void*);
    void* arg;
} denpocket_pthread_start_t;

static inline DWORD WINAPI denpocket_pthread_trampoline(LPVOID param) {
    denpocket_pthread_start_t* s = (denpocket_pthread_start_t*)param;
    void* (*fn)(void*) = s->start;
    void* arg = s->arg;
    free(s);
    fn(arg);
    return 0;
}

static inline int pthread_create(pthread_t* thread, const pthread_attr_t* attr, void* (*start_routine)(void*), void* arg) {
    (void)attr;
    if (!thread || !start_routine) {
        return -1;
    }
    denpocket_pthread_start_t* s = (denpocket_pthread_start_t*)malloc(sizeof(denpocket_pthread_start_t));
    if (!s) {
        return -1;
    }
    s->start = start_routine;
    s->arg = arg;
    HANDLE h = CreateThread(NULL, 0, denpocket_pthread_trampoline, s, 0, NULL);
    if (!h) {
        free(s);
        return -1;
    }
    *thread = h;
    return 0;
}

static inline int pthread_join(pthread_t thread, void** retval) {
    (void)retval;
    if (!thread) {
        return 0;
    }
    WaitForSingleObject(thread, INFINITE);
    CloseHandle(thread);
    return 0;
}

static inline int pthread_mutex_init(pthread_mutex_t* mutex, const pthread_mutexattr_t* attr) {
    (void)attr;
    if (mutex) {
        InitializeSRWLock(mutex);
    }
    return 0;
}

static inline int pthread_mutex_destroy(pthread_mutex_t* mutex) {
    (void)mutex;
    return 0;
}

static inline int pthread_mutex_lock(pthread_mutex_t* mutex) {
    AcquireSRWLockExclusive(mutex);
    return 0;
}

static inline int pthread_mutex_trylock(pthread_mutex_t* mutex) {
    return TryAcquireSRWLockExclusive(mutex) ? 0 : EBUSY;
}

static inline int pthread_num_processors_np(void) {
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    return si.dwNumberOfProcessors > 0 ? (int)si.dwNumberOfProcessors : 1;
}

static inline int pthread_mutex_unlock(pthread_mutex_t* mutex) {
    ReleaseSRWLockExclusive(mutex);
    return 0;
}

static inline int pthread_cond_init(pthread_cond_t* cond, const pthread_condattr_t* attr) {
    (void)attr;
    if (cond) {
        InitializeConditionVariable(cond);
    }
    return 0;
}

static inline int pthread_cond_destroy(pthread_cond_t* cond) {
    (void)cond;
    return 0;
}

static inline int pthread_cond_wait(pthread_cond_t* cond, pthread_mutex_t* mutex) {
    return SleepConditionVariableSRW(cond, mutex, INFINITE, 0) ? 0 : -1;
}

static inline int pthread_cond_signal(pthread_cond_t* cond) {
    WakeConditionVariable(cond);
    return 0;
}

static inline int pthread_cond_broadcast(pthread_cond_t* cond) {
    WakeAllConditionVariable(cond);
    return 0;
}

typedef INIT_ONCE pthread_once_t;
#define PTHREAD_ONCE_INIT INIT_ONCE_STATIC_INIT

static inline BOOL CALLBACK denpocket_once_trampoline(PINIT_ONCE once, PVOID param, PVOID* ctx) {
    (void)once;
    (void)ctx;
    void (*fn)(void) = (void (*)(void))param;
    if (fn) fn();
    return TRUE;
}

static inline int pthread_once(pthread_once_t* once_control, void (*init_routine)(void)) {
    if (!once_control || !init_routine) return -1;
    return InitOnceExecuteOnce(once_control, denpocket_once_trampoline, (PVOID)init_routine, NULL) ? 0 : -1;
}

#ifdef __cplusplus
}
#endif
