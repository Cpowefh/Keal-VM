/* Original Keal-VM kernel-clock adapter, independent of JNI. */
#ifndef KEAL_VM_GUEST_CLOCK_SOURCE_H
#define KEAL_VM_GUEST_CLOCK_SOURCE_H
#include <stdint.h>
typedef enum { GUEST_CLOCK_UPTIME, GUEST_CLOCK_ELAPSED, GUEST_CLOCK_THREAD_CPU } guest_clock_kind;
int guest_clock_read_ns(guest_clock_kind kind, int64_t *value);
int guest_clock_read_ms(guest_clock_kind kind, int64_t *value);
#endif
