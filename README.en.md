# Keal-VM

[English](README.en.md) · [简体中文](readme.md)

Keal-VM is an experimental virtual machine delivered as a standalone Android app
that runs an unmodified Android 15 system with ordinary app permissions
(no Termux or root required); Termux is only used for development and building. The Android client
is built with Kotlin and Miuix, `guest-bootstrap/` initialises the guest from
Android/Linux sources, and `host-app/src/main/cpp/` implements the guest stream,
display, IPC and installation services.

> **Status: 0.0.1-Preview.** The guest reaches a stage where frames are
> produced, but a full Android desktop and guest app installation are not yet
> verified. **desktop_verified=no.** This project never reports unverified
> results as success.

## Capabilities and verification boundary

| Capability | Status | Evidence |
| --- | --- | --- |
| Guest display stream (576×960, 3:5 aspect, centred) | Implemented | Real-guest EGL window test |
| Surface submission counters (CPU and GLES paths) | Fixed and verified | 310 GLES posts / 311 frames, 0 swap failures |
| Booting the Android 15 guest | **Partial**: blocked by AlarmManager identity check | `BOOT_ATTEMPT BLOCKED_ALARM_PACKAGE_UID` |
| Guest desktop, app installation, on-device App acceptance | **Not verified** | Not claimed as success |

## Version and package names

| Channel | versionName | applicationId |
| --- | --- | --- |
| Release | `x.x.x-Release` | `keal.vm` |
| Beta | `x.x.x-Beta` | `keal.vm.beta` |
| Preview (current) | `0.0.1-Preview` | `keal.vm.preview` |

Display name: `Keal-Vm`.

## Release files

- `Keal-Vm-0.0.1-Preview-full.apk` (~669 MiB, SHA-256
  `3ac4bea0500ecc1db457f73ae8f0541bcc19c608bca72a61122029abe4d88670`):
  GUI, all native libraries and guest payloads; **directly installable**.
- `Keal-VM-Redroid15-arm64-runtime.tar.gz` (~1.41 GiB, SHA-256
  `5c12f23f2088a2bc2cea0fd2c6506e22a7cdf1990c004eeb53ebd76244d44e3e`):
  Redroid 15 (Android 15, arm64) system payloads and expanded APEXes needed
  for a source build, distributed as-is with upstream notices in
  `licenses/android-system-NOTICE.xml`.
- Both files have `.sha256` sidecars.

The APK is v3-signed and 16 KiB aligned: `keal.vm.preview`, versionCode 1,
17 native libraries. The signing certificate is held by the developer and is
not in the repository or release.

## Quick install

1. Download the APK and its `.sha256`, then run
   `sha256sum -c Keal-Vm-0.0.1-Preview-full.apk.sha256` in any terminal (e.g. Termux).
2. Install the APK (~700 MiB; ensure enough storage).
3. Open `Keal-Vm` to start the guest.

## Known limitations and errors

- Guest boot is rejected at `AlarmManagerService`: the host kernel denies
  `timerfd_create(8)` (EPERM) and the caller UID is not 1000. This is reported
  truthfully as `BLOCKED_ALARM_PACKAGE_UID` and is **not fixed** for now.
- The guest image itself lacks `/product/etc/aconfig_flags.pb` and
  `/system_ext/etc/aconfig_flags.pb` (as in the upstream image), so ENOENT
  appears in logs.
- Features depending on host kernel support (fs-verity, SELinux, psi) are
  limited by the Android 14 phone host.
- On-device desktop acceptance has not been completed; daily use is not claimed.

## Building

A source build needs your own Android SDK, NDK 30.0.15729638, Kotlin 2.1.20
compiler, Miuix 0.4.5 dependencies and the Redroid 15 system payload.
**Neither the repository nor the release contains SDK/NDK.**
See [docs/BUILDING.md](docs/BUILDING.md).

## Layout

```
host-app/          Kotlin host UI, JNI/C and Rust native libraries
guest-bootstrap/   KealBootstrap guest initialisation
tests/             Source, component and packaging regression tests
tools/             Audit, packaging and verification tools
scripts/           Manual build scripts
docs/              Build and test documentation
licenses/          Original third-party license texts (Android NOTICE, dependencies)
```

## Testing

See [docs/TESTING.md](docs/TESTING.md). Tests report only what was actually
observed and contain no desktop or full-boot success claims.

## License

Keal-VM's own code is released under **AGPL-3.0**; the full text is in
[LICENSE](LICENSE). Third-party components (Android/AOSP, Redroid, Miuix,
Kotlin, Compose, ...) keep their original licenses; see
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) and [licenses/](licenses/).
