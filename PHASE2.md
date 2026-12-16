# 阶段 2：真实路径拦截（不重编译 Bionic 的方案）

## 目标与决策

阶段 1 的 `vm_paths_map()` 需要调用方**显式调用**，真实客体代码（AOSP framework、ART）不会配合。目标是让任意代码调用 `open("/system/...")` 时**自动**被重定向。

### 为什么选择 interposer 而非重编译 Bionic

分析 AOSP `android-15.0.0_r36` bionic 源码后确认：完整编译 libc 需要 Soong + 大量外部依赖（llvm-project libc++ 21、system/core、libbase、libziparchive、external/{jemalloc,scudo,...}），在独立 workspace 里搭建成本极高。

替代方案：**ELF 符号 interposer**——导出与 Bionic 同名的 libc 函数，在调用真实现前重写路径。AOSP 源码分析证实了可行的拦截点：

| AOSP 源码位置 | 函数链 | 拦截符号 |
|---|---|---|
| `libc/bionic/open.cpp` | `open/open64/openat/openat64 → __openat(syscall)` | `open`, `open64`, `openat`, `openat64` |
| `libc/bionic/stat.cpp` | `stat → fstatat → syscall` | `stat`, `stat64`, `fstatat`, `fstatat64` |
| `libc/bionic/lstat.cpp` | `lstat → fstatat(AT_SYMLINK_NOFOLLOW)` | `lstat`, `lstat64` |
| `libc/bionic/faccessat.cpp` | `faccessat → __faccessat(syscall)` | `access`, `faccessat` |
| `libc/bionic/realpath.cpp` | `realpath → open → readlink` | `realpath` |
| `libc/stdio/` | `fopen/freopen → open` | `fopen`, `freopen` |
| `libc/SYSCALLS.TXT` | syscalls 由生成器从模板产出 | 只需覆盖高层导出符号 |
| `linker/linker.cpp:1047 open_library()` | dlopen → openat | 被上面的 `openat` 覆盖 |

Bionic 的 `libc.map.txt` 确认了这些符号都是导出 API，可被 interpose。

## 实现

`host-app/src/main/cpp/guest_shim.c` 导出了 17 个 interposer：

```
open, open64, openat, openat64,
stat, stat64, lstat, lstat64, fstatat, fstatat64,
access, faccessat,
fopen, freopen, realpath,
renameat, unlinkat, mkdirat
```

每个函数的逻辑：

```
1. rewrite(path)          -> vm_paths_map("/system/bin/sh" -> "<rootfs>/system/bin/sh")
2. record()               -> 记录拦截次数与最后一次映射（供自检）
3. real = dlsym(RTLD_NEXT, "open")
4. return real(mapped_path, ...)
```

`realpath()` 还做了反向映射：真 libc 返回的宿主绝对路径会被转回客体视角。

初始化：constructor 从环境变量 `VM_ROOTFS`/`VM_HOST_ROOT`/`VM_STATE_ROOT` 读取映射根（与 AOSP 客体运行时约定一致）。

## 验证结果

### Linux（LD_PRELOAD，决定性证据）

```
gcc -shared -fPIC guest_shim.c vm_paths.c -ldl -o libguestshim.so
gcc shim_test.c -ldl -o shim_test
VM_ROOTFS=/tmp/vmshimroot VM_STATE_ROOT=/tmp/vmshimroot/state \
  LD_PRELOAD=./libguestshim.so ./shim_test
```

测试程序**直接调用** `stat/open/access/fopen("/system/bin/sh")`，不知道 shim 存在：

```
[OK] 读到的是客体私有目录里的文件（不是宿主 /system）
[OK] access(/system/bin/sh) 成功
[OK] fopen(/system/bin/sh) 成功
shim 拦截次数: 5
最后重写: /system/bin/sh -> /tmp/vmshimroot/system/bin/sh
[OK] 相对路径正常打开（未被误重写）
=== 全部通过 (0 项失败) ===
```

这证明路径重定向可以在 libc 层自动生效，无需修改调用方。

### Android APK

新 APK 已构建：`build-manual/Keal-VM-signed.apk`（57K，含 shim 的 `.so` 33K）。

App 里新增了自检按钮输出 `shimState()`：主动调用 `fopen("/system/bin/sh")` 和 `stat()`，对比拦截计数变化，显示 `SHIM ACTIVE` 或 `SHIM INACTIVE`。

> **真机验证结果（2026-11-29）：`STATUS: SHIM ACTIVE`** ✅
> `interpose_count=2 -> 4`，路径 `/system/bin/sh` 被自动重写到 `<rootfs>/system/bin/sh`。
> Android linker 上 interposer 方案成立，可直接进入阶段 3。

### 真机验证发现的 bug 与修复

截图里发现 `ro.product.model=` 变空（阶段 1 时是 `Keal-VM Guest`）。根因：

- shim 是全局 interposer，宿主 App 自己调用 `fopen("/data/user/0/.../files/guest/guest.prop")` 时，
  `/data/...` 被当成客体路径误重写到 `<rootfs>/data/...`，导致属性文件加载失败。

两层修复：

1. **`vm_paths.c` 加宿主沙箱排除前缀**：由 rootfs 推导 `<files>/guest`，
   凡以该前缀开头的路径原样返回，不参与重定向。
2. **`vm_props.c` 用 raw `syscall(SYS_openat, ...)` 加载属性文件**，
   绕过 libc 层的 interpose，保证宿主读写自身配置可靠。

验证：Linux `host_test` 全部通过，`ro.product.model=Keal-VM Guest` 恢复。

## AOSP 源码位置

`/workspace/Keal-VM/aosp/bionic`（浅克隆 `android-15.0.0_r36`，86M，来自 USTC 镜像）。仅用于分析拦截点，未修改或重编译。

## 下一步

1. 真机安装新 APK，点「自检」确认 `SHIM ACTIVE`
2. 若 inactive，调整 so 加载顺序或用 `--wrap` 链接期方案
3. 阶段 3：获取 Redroid 15 镜像并解包到 rootfs 布局
