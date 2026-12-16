# 测试说明

## 无客体依赖的源码回归

```sh
python3 tools/audit_source.py
python3 tests/source_snapshot_regression.py
```

需要 Python 3.11+、Bash、Clang（或 CC）及系统头文件。测试在独立临时副本运行，
涵盖软件身份、源码语法、清理选择、归档保留、图标、IPC/诊断锁、导出门禁、transport、
Composer 策略、installd 父目录、属性临时文件与重复打包。
这些结果不证明 App 启动、完整客体 Android 或桌面可见。宿主 EGL/GLES 成功也不等于客体 GPU 直通；Surface 提交只在 `eglSwapBuffers` 成功后计数。

## 工具链测试

- `tests/rust_memory_regression.py`：本地 NDK/Rust，覆盖内存、路径、解包和显示边界。
- `tests/display_direct_jni_regression.py`：构建 Rust 前置 archive，再验证 JNI；需 NDK/JDK。
- `tests/graphics_payload_policy_test.py`、`tests/host_battery_snapshot_test.py`：Kotlin/JDK 策略测试。
- Java framework 策略测试：需 platform 35 `android.jar`。
- `tests/host_gles_regression.py`：实际宿主 EGL/GLES，仅代表开发 UID 的宿主能力。
- `tests/display_egl_window_test.c`：用测试帧、EGL window surface 和 `AImageReader` 检验真实 swap、像素回读、重复帧/无效 surface 计数；不启动客体、不证明 App UID 或桌面可见。
- `tests/host_display_packaged_verify.py`：检查指定签名 APK 的 EGL swap JNI/DEX 静态连线；不执行 App。
- `tests/guest_composer_integration.py`：原版 Composer 接口组件测试；不是 SurfaceFlinger 驱动的桌面启动验收。

## 完整开发回归

```sh
python3 tools/check_prerequisites.py regression
bash scripts/run_termux_regressions.sh
```

完整回归需要签名 APK、本地原版镜像、真实载荷、独立基线 APK 和开发夹具。
外部基线放在 `tests/fixtures/external/baseline-v9.apk`，仅应为经独立核验的实际历史输入，
不能用当前 APK 或占位文件代替。目录名称中性化不改变证据身份；旧协议需要独立适配，
当前没有宣称完整基线协议兼容或全量回归通过。

`diagnostics/` 是运行输出目录，不随源码包发布。诊断源码在 `tests/fixtures/boot-diagnostic/`，
入口为 `tools/run_boot_diagnostic.py`。可选开发注入功能不进入生产 APK，不是权限授予机制。

`tools/export_verified_candidate.py` 仍要求同一 APK 哈希、全部验证结果及冻结源码哈希。
源码更改后必须重新取得证据，不能沿用旧结果。构建、签名、解包、静态显示链路通过，
均不等于完整客体桌面或安装后 App UID 验收通过。
