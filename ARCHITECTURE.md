# Keal-VM 架构与演进路线

## 核心假设

> 不用 root、不用容器，在普通 Android App 进程里跑起另一个 Android 客体。

实现这个假设需要解决三个根本问题（原型已逐一验证可行）：

| 问题 | 原型的解法 | 完整实现的做法 |
|---|---|---|
| 客体路径与宿主冲突 | `vm_paths_map()` 把 `/system` 等重定向到 App 私有目录 | 修改 Bionic linker/libc，拦截 `openat`/`stat`/`dlopen` 等所有路径 syscall |
| 属性系统冲突 | `vm_props` 独立内存表，不碰宿主属性区 | 自建属性服务 + linker 补丁让 libc 读写私有属性区 |
| 进程间通信 | Unix socket 桥 + 长度前缀帧 | Binder/hwbinder 传输桥、设备代理、netd/dnsresolver 端点 |

## 原型运行模型（已实现）

```
宿主 App（MainActivity）
    │  GuestRuntime.boot()
    ▼
C 层 vm_guest_boot()  [相当于 init]
    ├── vm_paths_init()    建立路径映射表
    ├── vm_props_init()    建立私有属性区 + 加载 guest.prop
    ├── vm_binder_host_init()  建立宿主端点
    ├── fork ×7            servicemanager / hwservicemanager / zygote / ...
    │      └── 客体进程：vm_paths_map() 自检 → socket 握手 → pause()
    ├── 收集 8 个握手 → 写 ready 标记
    └── sys.boot_completed = 1
```

`tests/host_test.c` 在普通 Linux 上验证了这三层机制；产物 APK 里包含 `libkeal_vm.so`，可直接在 arm64 Android 设备安装运行。

## 演进到完整 Android 15 客体

```
阶段 1（已完成）：原理骨架
   ↓
阶段 2：真实 Bionic 运行时
   - 获取 AOSP android-15.0.0_r* 的 bionic 源码（linker/libc/libdl/libm）
   - 打补丁：guest_library_name()、GuestPaths::hostPath()、私有属性区
   - 用 NDK clang 编译为 arm64 .so
   ↓
阶段 3：用户空间镜像
   - 获取 Redroid 15 的 tar 镜像（arm64）
   - 解包 rootfs + 展开 APEX（ART / framework / HAL / 系统 APK）
   - 按客体布局解到 App 私有目录（A10VM_ROOTFS / A10VM_HOST_ROOT 环境变量）
   ↓
阶段 4：完整桥接
   - Binder / hwbinder 传输桥
   - 设备节点代理（/dev/* 映射到宿主或软件仿真）
   - 属性服务、netd/dnsresolver、guest log
   ↓
阶段 5：图形与输入
   - goldfish EGL/GLES + gralloc + HWC
   - SurfaceFlinger 在客体合成 → 帧经 GPU socket 交宿主显示
   - 宿主触摸事件转发进客体 InputReader
   ↓
阶段 6：宿主 App 集成
   - FrameworkSession：清单解析、uid/gid、日志、就绪标记
   - ROM 打包格式（assets + jniLibs + manifest → zip）
```

## 关键约束

- **arm64-only**：NDK 工具链和 AOSP 15 目标都是 `aarch64-linux-android`。
- **API 35**：`compileSdk 35`、`aarch64-linux-android35-clang`、platform `android-35`。
- **无 root**：所有路径都在 `Context.getFilesDir()` 之下；不访问宿主 `/system`、`/data`。
- **无容器**：不创建新的 mount namespace，不调用 `unshare`/`chroot`；隔离是 libc 层 + 桥接层实现的。

## 构建说明

主推 `scripts/build_manual.sh`：纯本地 SDK/NDK，不依赖 Maven/Gradle 网络下载。

- 已修复 NDK wrapper 脚本中硬编码的 Termux shebang（136 个）
- `zipalign` 是 Android ELF，无法在本机执行 → 用 Python 重打包实现 4 字节对齐
- `apksigner` 通过 `java -jar $BT/lib/apksigner.jar` 直接调用

Gradle 构建（`:host-app:assembleDebug`）也可作为备选；依赖走阿里云镜像，
但首轮下载 AGP 传递依赖较慢，内存有限时建议 `org.gradle.jvmargs=-Xmx1024m`。
