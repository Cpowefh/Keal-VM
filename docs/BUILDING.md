# 构建说明

## 源码与外部输入

源码包包含项目源码、测试、资源及载荷校验元数据，不含客体镜像、工具链、签名私钥和 APK。
生成 APK 需要与元数据匹配的本地输入；不保证从任意镜像或空环境完成字节级复现构建。

- `redroid15/fullroot/`：原版展开镜像，包含 APEX 内容。
- `host-app/src/main/assets/boot-rootfs.tar.gz`：项目基础客体包。
- 同目录的 `graphics-supplement.tar.gz`、`guest-apps.tar.gz` 及配套元数据。
- `apex-supplement.tar.gz` 由手工构建使用当前引导 JAR 与本地镜像重新生成。
- `.keys/debug.keystore`：使用者自行准备的开发签名，不能上传。
  当前手工脚本面向标准 debug 口令，不应作为生产签名方案。

自有客体配置统一使用 `keal_vm-` 前缀。基础包格式要求 regular-file USTAR，
原版客体 ELF/JAR/APK 保持字节不变；路径、归档内容或版本变化必须重新生成真实哈希，
不能改写元数据来跳过校验。重新打包已有固定基础包使用 `tools/repack_boot.py`。
从空镜像开始生成基础包还需要实际 classpath/property 清单和预处理状态，当前没有完整自动准备器。

## Termux 工具链

- AArch64 Android / Termux；JDK 21；Python 3.11+；Bash、Clang、readelf、nm、aapt2。
- Rust 目标 `aarch64-linux-android`，本地开发使用 Rust `1.100.1`。
- Android platform 35、Build Tools `35.0.0`。
- 脚本固定 NDK 路径 `30.0.15729638/toolchains/llvm/prebuilt/linux-arm64`。
  这是本地开发布局，不保证任意官方 SDK 安装具有相同工具。
- JVM Kotlin 编译器 `2.1.20`，应用 stdlib `2.0.21`，位于 `.toolchain/kotlin-2.1.20/`。
  `scripts/setup_kotlin.py` 会联网下载并校验远端校验侧文件，不是完全离线安装器。

默认 SDK 在 `.toolchain/android-sdk/`；手工构建支持 `ANDROID_SDK_ROOT`。
部分开发测试仍使用项目内工具链路径。所有工程路径应从脚本位置计算，不能依赖固定 HOME。
镜像下载工具含外部镜像源配置；使用前自行核验可用性与 digest，不应信任可变标签。

## 手工构建

```sh
python3 tools/check_prerequisites.py manual
bash scripts/build_manual.sh
```

构建替换本项目 `build-manual/`，重编 native、宿主 Kotlin/DEX、客体引导 Java/DEX/JAR，
重新打包 APEX，生成 `build-manual/Keal-VM-signed.apk`。
生产构建使用白名单资产；开发探针不进入默认 APK。
预检查仅检验文件存在与部分大小，后续仍必须通过哈希、编译、签名和对齐检查。

```sh
python3 tools/verify_apk.py --work-dir ../apk-verification
```

验证目录必须不存在。该工具针对固定开发证书与当前输入做验证，不是安装、启动或发布合规认证。
使用其他证书需要明确配置签名检查，不能冒充原开发者身份。

## Gradle 路线

AGP `8.7.3`、Kotlin 插件 `2.0.21`；仓库为 Google、Maven Central 和 Gradle Plugin Portal。
未附 Gradle Wrapper。CMake/Gradle 路线尚未完全覆盖手工流程的客体 ELF 复制、Rust 可执行载荷、
Java 引导、APEX、白名单载荷和签名步骤，不能将 assembleDebug 视为与手工候选等价。

## 源码归档

```sh
python3 tools/package_source.py --verify
python3 tools/package_source.py --output ../Keal-VM-0.0.2-Preview-source.tar.gz
```

`SOURCE_MANIFEST.sha256` 不包含它自己。源码更改经审查后用 `--write-manifest` 更新。
输出在源码树外，不能覆盖已有文件；归档顺序、属主、权限和时间规范化。
在相同 Python/zlib 实现下可重复打包验证，不能据此宣称 APK 字节级可复现。
