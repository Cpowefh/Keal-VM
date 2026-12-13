#define _GNU_SOURCE 1
#include "guest_clock_source.h"
#include <errno.h>
#include <limits.h>
#include <time.h>

int guest_clock_read_ns(guest_clock_kind kind, int64_t *value) {
    if (!value) { errno = EINVAL; return -1; }
    clockid_t id;
    switch (kind) {
        case GUEST_CLOCK_UPTIME: id = CLOCK_MONOTONIC; break;
        case GUEST_CLOCK_ELAPSED: id = CLOCK_BOOTTIME; break;
        case GUEST_CLOCK_THREAD_CPU: id = CLOCK_THREAD_CPUTIME_ID; break;
        default: errno = EINVAL; return -1;
    }
    struct timespec ts;
    if (clock_gettime(id, &ts) != 0) return -1;
    if (ts.tv_sec < 0 || ts.tv_nsec < 0 || ts.tv_nsec >= 1000000000L ||
        (uint64_t)ts.tv_sec > (uint64_t)(INT64_MAX - ts.tv_nsec) / 1000000000ULL) {
        errno = ERANGE;
        return -1;
    }
    *value = (int64_t)ts.tv_sec * 1000000000LL + ts.tv_nsec;
    return 0;
}

int guest_clock_read_ms(guest_clock_kind kind, int64_t *value) {
    if (!value) { errno = EINVAL; return -1; }
    int64_t ns;
    if (guest_clock_read_ns(kind, &ns) != 0) return -1;
    *value = ns / 1000000LL;
    return 0;
}
