# Keal-VM

[简体中文](readme.md) · [English](README.en.md)

Keal-VM 是一个独立运行的 Android 应用，以普通 App 权限运行原版 Android 15 系统
的虚拟机实验项目（不依赖 Termux 或 Root）。Termux 仅用于开发与构建。安卓客户端是 Kotlin + Miuix 界面，
`guest-bootstrap/` 是基于 Android/Linux 源码构建的客体初始化程序，
`host-app/src/main/cpp/` 负责客体流、显示、IPC 与安装服务。

> **当前状态：0.0.1-Preview。** 客体可以启动到有帧输出的阶段，
> 但完整 Android 桌面与客体应用安装尚未验证通过。
> **desktop_verified=no**。本项目不会把未验证的结果描述为成功。

## 功能与验证边界

| 能力 | 状态 | 证据 |
| --- | --- | --- |
| 客体显示流（576×960，3:5 等比居中） | 已实现 | 真实客体 EGL 窗口测试 |
| Surface 提交计数（CPU / GLES 两条路径） | 已修复并验证 | 310（GLES）/ 311 帧，0 次 swap 失败 |
| 启动 Android 15 客体 | **部分**：被 AlarmManager 身份检查阻断 | `BOOT_ATTEMPT BLOCKED_ALARM_PACKAGE_UID` |
| 客体桌面、应用安装、真机 App 内验收 | **未验证** | 不作为成功声明 |

## 版本与包名

| 渠道 | versionName | applicationId |
| --- | --- | --- |
| Release | `x.x.x-Release` | `keal.vm` |
| Beta | `x.x.x-Beta` | `keal.vm.beta` |
| Preview（当前） | `0.0.1-Preview` | `keal.vm.preview` |

显示名：`Keal-Vm`。

## 发布文件

- `Keal-Vm-0.0.1-Preview-full.apk`（约 669 MiB，SHA-256
  `3ac4bea0500ecc1db457f73ae8f0541bcc19c608bca72a61122029abe4d88670`）：
  含 GUI 界面、全部原生库以及客体系统载荷，**可直接安装**。
- `Keal-VM-Redroid15-arm64-runtime.tar.gz`（约 1.41 GiB，SHA-256
  `5c12f23f2088a2bc2cea0fd2c6506e22a7cdf1990c004eeb53ebd76244d44e3e`）：
  构建所需的 Redroid 15（Android 15，arm64）系统载荷与已展开的 APEX，
  按 `licenses/android-system-NOTICE.xml` 中的上游通知原样分发。
- 两个文件均附带 `.sha256` 校验文件。

APK 已用 v3 签名并做 16 KiB 对齐：`keal.vm.preview`、versionCode 1、
17 个原生库。签名证书由开发者持有，不在仓库或发布物中。

## 快速安装

1. 下载 APK 与 `.sha256`，使用任意终端（如 Termux）执行 `sha256sum -c Keal-Vm-0.0.1-Preview-full.apk.sha256`。
2. 安装 APK（约 700 MiB，需要足够存储空间）。
3. 打开 `Keal-Vm` 启动客体。

## 已知限制与错误

- 客体启动在 `AlarmManagerService` 处被拒绝：宿主内核禁止
  `timerfd_create(8)`（EPERM），且调用方 UID 不是 1000。
  错误被如实保留并报告为 `BLOCKED_ALARM_PACKAGE_UID`，目前**不修复**。
- 客体镜像本身缺少 `/product/etc/aconfig_flags.pb` 与
  `/system_ext/etc/aconfig_flags.pb`（原版镜像即如此），日志中会出现 ENOENT。
- fs-verity、SELinux、psi 等依赖宿主内核能力的功能受 Android 14 手机限制。
- 未在真机上完成 App 内桌面验收；不承诺可日常使用。

## 构建

源码构建需要自行准备 Android SDK、NDK 30.0.15729638、
Kotlin 2.1.20 编译器、Miuix 0.4.5 依赖以及 Redroid 15 系统载荷。
**仓库与 Release 都不包含 SDK/NDK**。详细步骤见 [docs/BUILDING.md](docs/BUILDING.md)。

## 项目结构

```
host-app/          Kotlin 宿主 UI、JNI/C、Rust 原生库
guest-bootstrap/   KealBootstrap 客体初始化
tests/             源码、组件与打包回归测试
tools/             审计、打包与校验工具
scripts/           手动构建脚本
docs/              构建与测试文档
licenses/          第三方许可原文（Android NOTICE、依赖许可）
```

## 测试

见 [docs/TESTING.md](docs/TESTING.md)。测试只报告实际观察到的结果，
不包含桌面或完整启动的成功声明。

## 许可

Keal-VM 自有代码以 **AGPL-3.0** 发布，全文见 [LICENSE](LICENSE)。
Android/AOSP、Redroid、Miuix、Kotlin、Compose 等第三方组件保留原许可，
说明见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) 与 [licenses/](licenses/)。
