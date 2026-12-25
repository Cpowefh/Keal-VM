# Keal-VM

[English](README.en.md) · [构建](docs/BUILDING.md) · [测试](docs/TESTING.md)

Keal-VM 是一个在普通 Android 应用进程中启动 Android 15 客体框架的实验项目。宿主使用 Kotlin 与 Miuix，原生层负责显示、路径适配和私有 IPC。运行 APK 不需要 Termux 或 Root；Termux 用于开发和打包。

**0.0.2-Preview 是开发预览版。** 已在独立诊断环境观察到客体帧输出，但这不等于桌面可用。当前尚未验证完整启动、Launcher、持久数据重启或客体应用安装。客体与宿主共享应用身份，本项目不是用于运行不可信代码的安全沙箱。

## 下载与安装

在本仓库的 **Releases → 0.0.2-Preview** 中选择 `Keal-Vm-0.0.2-Preview-full.apk` 和同名 `.sha256` 文件。APK 已包含客体载荷，不必另下运行时。仅支持 `arm64-v8a`，最低 Android 10（API 29）。请为安装及首次解包预留足够空间。

```sh
sha256sum -c Keal-Vm-0.0.2-Preview-full.apk.sha256
```

| 项目 | 值 |
| --- | --- |
| 显示名 | Keal-Vm |
| 包名 | `keal.vm.preview` |
| 版本 | `0.0.2-Preview`（versionCode 2） |
| APK 字节数 | 701,769,458 |
| APK SHA-256 | `c3c398aa1cdd5e09aaa7881f40ce59927f4b63af2b72f4d48feaba47f82b8931` |

## 进展与限制

- 本版收录独立系统服务类路径、私有 Binder、Connectivity 资源读取及 Unix 控制 socket 路径适配的开发进展。沿用原签名、图标与应用身份。
- 最近一次完整诊断启动在创建 ConnectivityService 时因缺少 `dnsresolver` 失败。单独运行原版 `netd` 时，它等待平台 BPF 初始化。现有兼容接口不代表真实内核 BPF、DNS 或网络已就绪。本版不含宿主网络桥接。
- 发布校验涵盖 APK 身份、签名、资源、ABI、载荷及 APEX 目录。未以该 APK 在安装后的应用身份下完成桌面验收。

## 源码与构建

`host-app/` 包含 Kotlin、JNI/C、Rust 和应用资源，`guest-bootstrap/` 包含 Java 引导程序，`scripts/`、`tools/` 与 `tests/` 提供构建、校验和测试工具。

源码树不包含 Android 镜像、APK、SDK/NDK、签名私钥、工作目录或客体用户数据。构建所需的外部输入见 [构建说明](docs/BUILDING.md)。原有 `Keal-VM-Redroid15-arm64-runtime.tar.gz` 保留在 `0.0.1-Preview` 发布中；本版不重复分发独立镜像。该文件不能代替全部构建输入。

## 许可

Keal-VM 自有代码以 [AGPL-3.0](LICENSE) 发布。第三方组件保留原许可，见 [第三方声明](THIRD_PARTY_NOTICES.md) 和 [许可文件](licenses/)。
