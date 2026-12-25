# 第三方组件与许可范围

项目主许可证为 AGPL-3.0，全文见 LICENSE。它不自动改变外部组件许可证。
发布者应核实逐文件权属、必要署名、NOTICE、源码提供及再分发条件。

- Android/AOSP、Redroid、ART、Bionic、SwiftShader、ANGLE、APEX 和客体 APK 等，
  遵循各自原始许可。项目配置文件重命名不改变原版组件的授权要求。
- SDK、NDK、Kotlin、JDK、Rust 与依赖未包含在源码包中；使用或再分发时核对发行许可。
- 图片、诊断夹具及项目源码保留现有声明；如发现遗漏，公开发布前应补齐。

本文件是许可范围说明，不是完整权属审计、法律意见或合规认证。

## 第三方组件和发布范围

- **Android 15 客体系统载荷**（来自 Redroid 15，arm64，镜像构建
  `BP1A.250505.005.D1`，安全补丁级别 2024-11-05）：以
  `Keal-VM-Redroid15-arm64-runtime.tar.gz` 在 0.0.1-Preview 提供。0.0.2-Preview 不重复发布该独立归档，完整 APK 内仍含客体载荷。
  system 与 vendor 分区的完整许可通知保存在
  `licenses/android-system-NOTICE.xml` 与 `licenses/android-vendor-NOTICE.xml`
  （由镜像内 `NOTICE.xml.gz` 解压得到，共 4497 + 1073 条文件记录），
  其中包含 Apache-2.0、GPL-2.0、BSD、MIT 等组件。
  Redroid 项目自身采用 Apache-2.0（上游 README 的 License 一节）；
  AOSP 主要采用 Apache-2.0，部分组件为 GPL/LGPL 等。
  对应源码由 upstream 项目（AOSP、Redroid）按其许可提供。
- **Miuix 0.4.5**（YuKongA 等，Apache-2.0）：POM 与依赖许可原文在
  `licenses/Miuix-0.4.5.pom`、`licenses/dependencies/`。其编译代码在 APK 内，源码仓库不包含编译依赖包。
- **Kotlin 2.1.20 / Jetpack Compose 等**：各自原许可，许可文本见
  `licenses/dependencies/`；源码构建时需自行获取，APK 内含编译后的运行依赖。

APK 内以编译形式包含上述依赖的代码，按各自许可要求随附本通知。
本仓库与 Release 不含 Android SDK/NDK、签名私钥或用户数据。
