# Keal-VM

[简体中文](README.md) · [Build](docs/BUILDING.md) · [Tests](docs/TESTING.md)

Keal-VM experiments with starting an Android 15 guest framework under an ordinary Android app UID. It uses a Kotlin/Miuix host, a native display and private IPC layer, and a Java guest bootstrap. Running the APK requires neither Termux nor root. Termux is used for development and packaging.

**0.0.2-Preview is an experimental build.** Guest frames have been observed in isolated diagnostics, not a verified desktop. Full boot, Launcher, restarts with persistent data and guest app installation remain unverified. The guest shares the host app identity; this is not a security sandbox for untrusted code.

## Install

Under **Releases → 0.0.2-Preview**, download `Keal-Vm-0.0.2-Preview-full.apk` and its `.sha256` file. The APK includes the guest payload. It targets `arm64-v8a` devices running Android 10 (API 29) or newer. Allow extra free space for first-run extraction.

```sh
sha256sum -c Keal-Vm-0.0.2-Preview-full.apk.sha256
```

- App: **Keal-Vm** · `keal.vm.preview` · versionCode 2
- APK: 701,769,458 bytes · SHA-256 `c3c398aa1cdd5e09aaa7881f40ce59927f4b63af2b72f4d48feaba47f82b8931`

This snapshot includes work on the standalone service classpath, private Binder, Connectivity resources and Unix control socket paths. It retains the previous signing identity and launcher artwork. The last full diagnostic attempt stopped at a missing `dnsresolver` during ConnectivityService construction. In a separate test, original `netd` waited for platform BPF initialization. Compatibility interfaces do not establish working BPF, DNS or networking. This build does not include a host network bridge. APK verification is not an installed-app boot test.

## Source and licensing

`host-app/` contains Kotlin, JNI/C, Rust and Android resources. `guest-bootstrap/` contains the Java bootstrap. See `scripts/`, `tools/` and `tests/` for build and validation tooling. The source tree excludes images, APKs, toolchains, private signing material, diagnostics and guest user data. See the [build guide](docs/BUILDING.md) for external inputs. The standalone Redroid runtime remains under `0.0.1-Preview`; it is not the entire build environment.

Project code: [AGPL-3.0](LICENSE). Third-party components retain their own licenses; see [notices](THIRD_PARTY_NOTICES.md) and [licenses](licenses/).
