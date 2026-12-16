#ifndef KEAL_VM_GUEST_COMPOSER_AIDL_H
#define KEAL_VM_GUEST_COMPOSER_AIDL_H
#include <android/binder_ibinder.h>
/* Experimental API compiled into libguestboot. Requires explicit contract-test
 * or private-software-service opt-in plus existing graphics/lifetime opt-ins.
 * Returns owned NDK Binder ref for PARTIAL real-HWC-backed contract testing.
 * Default contract-test mode has no publication; separate explicit private
 * service experiment enables actual registration. No hardware declaration, no
 * stable-version/hash claim and no SurfaceFlinger/display/desktop readiness.
 * One display, bounded metadata/layer/target slots and kernel sync_file acquire
 * waits are supported. All acquires share a 250ms pre-mutation wait budget;
 * timeout returns NO_RESOURCES without modifying HWC/cache state. This is CPU
 * synchronization, not asynchronous rendering or hardware acceleration.
 * Real HWC present/release-fence outputs are collected with owned-FD cleanup;
 * only nonnegative real sync_file FDs are serialized (including error fences).
 * HDR queries use actual original HAL data. A caller-owned HWC1 C API shim
 * IMPLEMENTS software NATIVE passthrough for unsupported legacy attribute 6.
 * This is a no-conversion compatibility mode, NOT a driver/hardware color
 * capability or an original-adapter-derived default (its default is invalid).
 * COLORIMETRIC maps to actual legacy setColorMode; extra intents fail. No
 * HDR, wide-gamut or tone-mapping hardware ability is invented.
 * The CPU stream profile uses a private, same-process original HWC output
 * consumer. Only a real validated stage is returned for presentOrValidate;
 * neither timed present nor adaptive refresh is implemented. The authenticated
 * host copy uses the actual frame FD matched against the current client target.
 * Full command handling and stable metadata remain missing. Private software
 * service mode is experimental, never a stable-conformance or desktop claim.
 * Unsupported schema/methods explicitly fail; decoded command failures use
 * CommandError payloads. This subset has no stable-version conformance claim.
 * Caller MUST drop every client, callback and composer reference to close
 * original HAL workers. Only one backend may be live in a process, with one
 * lifetime client only. Teardown must be outside callbacks, after all callers
 * and client callbacks quiesce; reentrant final release/fork is unsupported. */
AIBinder *guest_composer_aidl_create_for_test(void);
#endif
