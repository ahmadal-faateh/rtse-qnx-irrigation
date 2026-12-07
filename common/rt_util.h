#pragma once
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <sys/neutrino.h>
#include <sys/syspage.h>
#include <sys/trace.h>

enum {
    PRIO_ACTUATOR = 50,
    PRIO_WATCHDOG = 45,
    PRIO_SENSOR   = 40,
    PRIO_STRESS   = 30,
    PRIO_SNAPSHOT = 15,
    PRIO_UDP      = 12
};

constexpr double ACTUATOR_DEADLINE_MS = 20.0;

inline double cycles_to_ms(uint64_t cycles) {
    return cycles * 1000.0 / (double)SYSPAGE_ENTRY(qtime)->cycles_per_sec;
}

inline double thread_cpu_ms() {
    timespec t;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

inline void burn_cpu_ms(double ms) {
    const double end = thread_cpu_ms() + ms;
    while (thread_cpu_ms() < end) {
        for (volatile int i = 0; i < 50000; i = i + 1) {
        }
    }
}

inline void trace_mark(const char *text) {
    TraceEvent(_NTO_TRACE_INSERTUSRSTREVENT, _NTO_TRACE_USERFIRST, text);
}

inline int start_thread(pthread_t *t, int prio, const char *name,
                        void *(*fn)(void *), void *arg) {
    pthread_attr_t a;
    sched_param p{};
    p.sched_priority = prio;
    pthread_attr_init(&a);
    pthread_attr_setinheritsched(&a, PTHREAD_EXPLICIT_SCHED);
    pthread_attr_setschedpolicy(&a, SCHED_FIFO);
    pthread_attr_setschedparam(&a, &p);
    int rc = pthread_create(t, &a, fn, arg);
    pthread_attr_destroy(&a);
    if (rc != EOK) {
        fprintf(stderr, "cannot start thread %s: %s\n", name, strerror(rc));
        return rc;
    }
    pthread_setname_np(*t, name);
    return EOK;
}
