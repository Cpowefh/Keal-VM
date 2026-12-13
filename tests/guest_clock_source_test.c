#define _GNU_SOURCE 1
#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>
static clockid_t observed;
static int failures;
static struct timespec sample = {123, 456789012};
static int fake_clock_gettime(clockid_t id, struct timespec *ts) {
    observed = id;
    if (failures) { errno = EIO; return -1; }
    *ts = sample; return 0;
}
#define clock_gettime fake_clock_gettime
#include "../host-app/src/main/cpp/guest_clock_source.c"
#undef clock_gettime
int main(void) {
    int64_t value = -123;
    assert(guest_clock_read_ns(GUEST_CLOCK_UPTIME, &value) == 0);
    assert(observed == CLOCK_MONOTONIC && value == 123456789012LL);
    assert(guest_clock_read_ms(GUEST_CLOCK_UPTIME, &value) == 0 && value == 123456);
    assert(guest_clock_read_ns(GUEST_CLOCK_ELAPSED, &value) == 0 && observed == CLOCK_BOOTTIME);
    assert(guest_clock_read_ms(GUEST_CLOCK_THREAD_CPU, &value) == 0 && observed == CLOCK_THREAD_CPUTIME_ID);
    assert(value == 123456);
    failures = 1; value = 987;
    assert(guest_clock_read_ns(GUEST_CLOCK_UPTIME, &value) == -1 && value == 987 && errno == EIO);
    assert(guest_clock_read_ms(GUEST_CLOCK_ELAPSED, &value) == -1 && value == 987);
    failures = 0; sample.tv_nsec = 1000000000L;
    assert(guest_clock_read_ns(GUEST_CLOCK_ELAPSED, &value) == -1 && value == 987 && errno == ERANGE);
    sample.tv_nsec = -1;
    assert(guest_clock_read_ns(GUEST_CLOCK_UPTIME, &value) == -1 && value == 987);
    sample.tv_nsec = 0; sample.tv_sec = -1;
    assert(guest_clock_read_ns(GUEST_CLOCK_UPTIME, &value) == -1 && value == 987);
    sample.tv_sec = INT64_MAX / 1000000000LL + 1;
    assert(guest_clock_read_ns(GUEST_CLOCK_UPTIME, &value) == -1 && value == 987);
    assert(guest_clock_read_ns((guest_clock_kind)99, &value) == -1 && errno == EINVAL);
    assert(guest_clock_read_ms(GUEST_CLOCK_UPTIME, NULL) == -1 && errno == EINVAL);
    puts("PASS: exact MONOTONIC/BOOTTIME/THREAD_CPUTIME_ID dispatch; nanosecond/millisecond units; failure, invalid timespec and overflow never fabricate a time value");
    return 0;
}
