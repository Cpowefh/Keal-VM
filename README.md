# Keal-VM

**Alpha · v53**  
Android 应用包名：`keal.vm` · 目标架构：`arm64-v8a` · 最低系统：Android 10 (API 29)

Keal-VM 是面向 AArch64 Android 的原生用户态兼容层实验，探索在普通 App 权限下，通过原版客体 ELF、受控文件路径映射、preload shim 和私有 Binder 运行 Android 客体用户态服务。不依赖 Root、Shizuku、CPU 指令集模拟器或独立客体内核。

> 项目仍处于早期开发阶段，尚未完成可交互客体桌面及客体内 APK 安装、运行闭环。编译成功、开发环境测试通过，不代表安装后的 App UID 已完成端到端验收。

## 主要组成

- **Kotlin 宿主**：运行控制、资源安装、诊断日志和 Surface / OpenGL ES 呈现。
- **C / JNI 兼容层**：客体进程监督、私有 IPC、文件路径适配和帧传输。
- **Rust 基础模块**：`no_std` 路径检查、解包、原子发布和显示边界处理。
- **Java 客体引导**：在原版 framework 上推进系统服务启动。

项目不提供独立客体内核或多 UID 安全隔离。Rust 模块可以缩小部分风险面，但不能消除 C、FFI、`unsafe`、并发及资源生命周期风险。

## 当前限制

- AlarmManager / AMS 的包与 UID 身份校验仍会阻止部分初始化操作。
- 原版 installd 的部分 Binder RPC 需要普通 App 不具备的系统身份。
- SurfaceFlinger / Composer 仍有不支持的命令和回退。
- 宿主 OpenGL ES 呈现不等于客体 GPU 加速或完整桌面已验证。

## 项目结构

```text
host-app/        Kotlin 宿主、C/JNI 与 Rust 模块
guest-bootstrap/ Java 客体引导
tests/           策略、边界、IPC、显示与资源测试
tools/           载荷打包、验证及源码归档工具
scripts/         Termux 手工构建和维护脚本
docs/            构建及测试说明
```

## 检查与构建

```sh
python3 tools/audit_source.py
python3 tests/source_snapshot_regression.py
python3 tools/check_prerequisites.py manual
```

准备完本地镜像、载荷、工具链与自己的开发签名后，可执行：

```sh
bash scripts/build_manual.sh
```

源码不包含大型客体镜像、SDK/NDK、历史测试基线或签名私钥，不能仅凭克隆源码完成构建。手工构建与 Gradle 路线的差异详见 [构建说明](docs/BUILDING.md)，测试范围和所需输入见 [测试说明](docs/TESTING.md)。

## 开发版 Release（无 Assets）

本次开发预发布版提供 `Keal-VM-v53-dev-no-assets.apk`：

| 项目 | 内容 |
| --- | --- |
| 应用名称 / 包名 | Keal-VM / `keal.vm` |
| 版本 | v53 · `0.53-installd-owner-vibrator`（versionCode 53） |
| 架构 / 最低系统 | `arm64-v8a` / Android 10（API 29） |
| APK 大小 | 15,809,068 字节（约 15.08 MiB） |
| 内置 Assets | **0 个** |

此 APK 保留宿主界面、DEX、Android 资源及 17 个 native 模块，**完全移除 `assets/` 目录**。
它用于界面和宿主侧开发测试，不是完整的客体运行包。当前没有载荷下载或外部导入流程，
不能单独启动客体 Android，尝试启动客体会遇到缺少资产的错误。

APK 沿用 Android Debug 开发签名，并非生产发行证书。包名与完整版本相同；安装时可能替换同包应用，
二者不能作为独立包共存。版本码仍为 53，不是新增功能或新的系统启动验收版本。

### 核验与下载

在仓库的 **Releases** 页面下载以下两个附件：

- `Keal-VM-v53-dev-no-assets.apk`
- `Keal-VM-v53-dev-no-assets.apk.sha256`

下载后可在 Termux / Linux 校验：

```sh
sha256sum -c Keal-VM-v53-dev-no-assets.apk.sha256
```

APK SHA-256：

```text
8a62339fcb8c4eab708e558a0763a5fcda63315169505f4bed0b68acb56d9c42
```

已完成 APK ZIP 完整性、包名与显示名、签名身份、v3 签名、16 KiB 对齐、零 Assets 和保留文件逐项 SHA-256 检查。
本次**没有安装或启动验证**，不代表完整 Android 客体启动通过。
公开核验摘要见 `reports/development-no-assets.json`。

### 本地生成无 Assets 版本

准备好已验证的完整 APK、Android build-tools、Java、Python、aapt2 和现有开发密钥后：

```sh
python3 tools/build_no_assets.py --project "$HOME/Keal-VM" --output "$HOME/KF/Keal-VM-v53-dev-no-assets.apk"
```

该脚本从完整 APK 生成独立的无资产签名变体；它不会重新编译源代码、自动安装、启动或上传。
输出已存在时拒绝覆盖。默认输出目录为 `~/KF`；`.build/` 是本地打包日志，不需要上传。
签名密钥、客体镜像和完整 APK 均不应纳入 Git 仓库或无 Assets Release。

## 开发者与协作署名

- Cpoweh
- ChatGPT 6.1-sol
- Deepseek-v4.1 Flash

## 许可证

项目采用 **AGPL-3.0**，全文见 [LICENSE](LICENSE)。第三方组件仍受各自许可证约束，详见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。
