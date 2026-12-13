#ifndef KEAL_VM_GUEST_REDROID_STREAM_H
#define KEAL_VM_GUEST_REDROID_STREAM_H
#include <stddef.h>
/* All functions return 0 or a positive errno. Explicit opt-in only:
 * KEAL_VM_REDROID_STREAM_LIFETIME=1 in saved guest execution environment.
 * No global method interception, service registration or display-ready claim.
 * prepare_close requires an actual caller-owned original raw HWC1 device;
 * serialize vs present, then MUST invoke the original device close (or the
 * owning original HWC2On1Adapter destructor). No caller may reuse a freed one.
 * copy_handle returns an owned fixed-size wire envelope borrowing the exact
 * original FD until synchronous original presentation finishes. Never close
 * that borrowed FD through the envelope. */
int guest_redroid_stream_validate_module(const void *original_HMI_symbol);
int guest_redroid_stream_prepare_close(void *original_raw_device);
int guest_redroid_stream_copy_handle(const void *original_handle,void *wire,size_t capacity);
#endif
