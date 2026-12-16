# Native Termux development environment

The active project is `$HOME/Keal-VM` (`/data/data/com.termux/files/home/Keal-VM`). Use the user-provided Termux MCP for edits, builds and tests. The old `/workspace/Keal-VM` is an unchanged rollback copy; it is NOT the active source tree.

## Supported commands

```sh
cd ~/Keal-VM
bash scripts/build_manual.sh
bash scripts/run_termux_regressions.sh
```

Optional: `source scripts/termux_env.sh`. No global shell profile or LD_LIBRARY_PATH/LD_PRELOAD is modified. The tested Android build path is the manual script, not an unverified Gradle/AGP build.

## Toolchain and signing

Native Termux Clang21.1.8/LLD compile against the migrated NDK30 API35 headers, CRT and ARM64 libraries. `tools/termux_ndk_cc.py` links explicitly instead of accepting the host driver's Termux RPATH/library search defaults. Native OpenJDK21.0.13.1 and aapt2 run without proot; D8/apksigner remain the original SDK35 Java tools. Native official zipalign replaces the previous full-Python APK rewrite. APK dependency audit rejects Termux-private runtime dependencies.

The original `.keys/debug.keystore` was transferred privately and hash-verified. Directory mode is700 and key mode600. Native build refuses to create a replacement key; the signer matches the existing v9 APK. No plaintext signing key was placed in shared storage.

## Current v12 work (2026-12-03)

VersionCode 12 / `0.12-real-shmem`, build `20261203-shmem-v12`, fixes the exact
`/dev/ashmem` path that the private mapper had incorrectly hidden. A real native
raw-syscall probe found the actual kernel character device; original guest libcutils
and JNI now use it, with genuine size/mapping/protection ioctls. No memfd flags,
UID/ownership, ELF files, ioctl successes or boot-completed state are fabricated.
Other `/dev` mapping and host-Binder rejection stay intact. The exact-device open
rejects creation/truncation, uses O_NOFOLLOW and validates the actual returned fd.

Actual native and Android SharedMemory API tests verify cross-process shared bytes,
Unix SCM_RIGHTS transfer, kernel-global new-write/new-execute rejection, no protection
upgrade and valid existing mappings. This does not add Binder FD-object transport.
Real SystemServer passes ApplicationSharedMemory initialization and enters bootstrap
services. The next PRIMARY missing dependency is `apexservice`; the subsequent
Watchdog HIDL failure is secondary. No fake APEX inventory/service is substituted.

See `diagnostics/shared-memory-20261203/README.md`, `verification.json` and `release.json`.
Full Android/desktop/APK execution and new installed-App-UID testing remain unverified.
The tested build path is native Termux manual compilation, not Gradle/AGP. Fixed guest
resource/cache version v9 is deliberately unchanged. v11/v10 artifacts are retained.

## Historical v11 work (2026-12-03)

Production is versionCode 11 / `0.11-live-properties`, build `20261203-properties-v11`.
The fixed guest Bionic's ORIGINAL shared-property allocation/read/update/serial/futex routines
now use an authenticated private App-owned area. Kernel identity/ownership is not fabricated;
ELF files and executable instructions are not patched. The pinned private context ABI is
explicitly build-ID/instruction gated and bootstrap-only. `persist.*` uses a locked, checked,
fsynced atomic private journal; readonly/control failures are never disguised as success.

The actual SystemServer classloader now inherits already-loaded guest runtime singletons with
the original SHARED namespace flag, scoped to the system-server role. This fixes the second-libc
static-TLS failure without changing ELF dependencies or borrowing host libraries. Real startup
commits its start properties and registers `system_server_dumper`.

Current next result: **BLOCKED_SHARED_MEMORY** in ApplicationSharedMemory.nativeCreate. No desktop,
APK execution or full Android boot is claimed. The installed App's new UID run remains untested.
See `diagnostics/property-service-20261203/README.md`, `verification.json` and `release.json` for
explicit scope/limits and artifact identity. The previous v10 section and migration JSON remain
historical. The tested build path is still the native Termux manual script, not Gradle/AGP.

## Historical v10 work (2026-12-02)

The current production build is versionCode 10 / `0.10-native-ipc`. It has only the real startup, stop and current-run export actions. Retired simulated-init/ELF/version-test code and payloads are not packaged in the default build. The old ART/property/clock fixtures remain developer regressions only.

Per-run diagnostics live in the installed app's private `files/diagnostics/run-*` directories. Default exports contain one run only. Private histories and app-owned published exports each use 3-run / 7-day / 50MiB retention, with the current/latest trace protected and never truncated. Resource roots and user data are not log-cleanup targets.

An original private Unix-socket Binder subset and actual service registry now support verified image-framework registration, lookup, synchronous cross-process calls, nested callbacks, actual peer PID/UID propagation, process-death notifications and in-flight death errors. This is cooperative user-space compatibility, not kernel Binder security or complete Binder/HIDL/FD/scatter-gather support. No host Binder fallback or fake privileges are used. `servicemanager.ready` is derived only from actual authenticated backend availability, not from a boot-success marker.

The genuine SystemServer startup currently reaches a write to `sys.system_server.start_count` and is blocked by the immutable property snapshot. Live property service, HIDL domain, full system-service startup, graphics/Launcher and APK installation/execution are not verified. **Full Android boot remains false.** The current APK also requires a new installed-app/device test; Termux UID results are not that test.

Current verification is written to `diagnostics/app-v10-20261202/verification.json` by `bash scripts/run_termux_regressions.sh`. Only a zero return code from that current file constitutes a passed regression suite, and even that does not mean Android boot completed. See the release notes in the same diagnostics directory. The build supports the manual native Termux path; Gradle/AGP is still unverified.

## Historical migration regression results and limits

The following paragraph describes the preserved v9 migration baseline, NOT the current production APK. See `TERMUX_MIGRATION.json` and `.migration/native-regression-result.json`. The actual native-built APK passes core ART, property-JNI and clock checks; its original resources/guest executables are byte-identical to v9. Real app_process/AndroidRuntime registration still reaches the intentional BLOCKED_PRIVATE_BINDER boundary. This migration does NOT implement Binder, prove full Android boot or claim a fresh installed-app test.

A native regression fixture initially wrote a writable DEX, which ordinary UID execution correctly refused. The fixture was aligned with the App's existing read-only DEX preparation; ART security checks were not disabled. Original failure evidence remains under `.migration/failures/`.

Historical diagnostic JSON/log paths remain historical; they were not mass-rewritten to pretend old results were produced in Termux. Executable source path adaptations and original source backups are recorded under `.migration/source-path-rewrites.json` and `.migration/original-source/`. Rebuildable extracted-root/Gradle caches and glibc-host LLVM/JDK executables were not transferred. SDK data and the pinned original Redroid archive/fullroot were preserved.

## Measured performance

Full native build measured55.05s (first build55.24s). The last original proot build was approximately57s, so no large whole-build acceleration is claimed from these samples. A same-image metadata scan over3612 regular files had median4.709663s in proot versus0.09277s in native Termux, approximately50.77x for that operation. Python versions, caches and symlink target classification differ; this is not a controlled universal performance benchmark or an APK runtime speed claim.

CMake/Ninja/Git/rsync are installed as native tools. Further Android C++/Gradle toolchain work must be verified separately rather than assuming every former Linux binary works on Android.
