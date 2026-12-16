# 阶段 3：真实客体 ELF（Redroid 15 镜像）

## 镜像源选择过程

目标镜像：`redroid/redroid:15.0.0_64only-latest`（arm64 layer，693612895 字节，sha256:698f1d07...）。

测速与特性探测结果：

| 镜像源 | manifest | Range | 速度 | 结论 |
|---|---|---|---|---|
| `registry-1.docker.io` | 不通 | - | - | 国内不可达 |
| `docker.1ms.run` | OK | 200（忽略 Range，重定向到 CloudFront 国内 CDN） | 1.5-2.5 MB/s 但不稳 | 单次全量下载易中断 |
| `docker.m.daocloud.io` | OK | 206 经代理，但重定向到 `production.cloudfront.docker.com` 国内被阻断 | 慢 | 不可用 |
| `m.daocloud.io/docker.io/...` | 403 DENIED | - | - | redroid 不在白名单 |
| **`docker.1panel.live`** | **OK（无需 token）** | **206 真分段，accept-ranges: bytes** | **~0.36 MB/s（32线程），源站带宽上限 ~1 MB/s** | ✅ **选定：稳定可续传** |

关键教训：很多镜像源"前面快后面慢"，且 302/307 重定向到 CloudFront 后会丢失 Range header，导致"假 Range"（返回 200 全量）。`docker.1panel.live` 直连不重定向，206 返回精确区间，是唯一可靠的多线程源。

## 下载方案

`tools/pull_1panel.sh`：32 线程分段下载，断点续传（每个 part 单独文件），完成后拼接并校验 sha256。

```bash
N=32 bash tools/pull_1panel.sh
```

即使 App 重启，已完成的分段不会丢；重新运行脚本会跳过已完成 part、续传未完成部分。

## 最小 ELF 验证计划

1. 解包 layer（`tar -xzf`）得到 rootfs
2. 找出关键文件：
   - `system/bin/linker64`（AOSP 动态链接器）
   - `system/bin/servicemanager`（最小服务进程）
   - `system/lib64/{libc.so,libbinder.so,libutils.so,libcutils.so,libbase.so}`
3. 通过 `vm_elf_exec()` 用 `linker64 <elf>` 方式执行
4. App 的「ELF测试」按钮调用 `nativeElfCheck()` 显示探测与执行结果

技术要点：客体 ELF 的 PT_INTERP 指向 `/system/bin/linker64`，在宿主上直接 exec 会用到宿主 linker（版本不匹配）。通过显式调用客体 linker 传入 ELF 路径规避；linker 与库加载时的路径解析由阶段 2 的 guest shim 重定向到 App 私有目录。

## 完成情况（2026-11-29）

### 镜像下载
- 选定 `docker.1panel.live`（无 token、真 Range 206、稳定）
- `tools/pull_1panel.sh` 32 线程断点续传，5 分钟下完 693,612,895 字节
- sha256 校验通过：`698f1d07c642a52dec5d3367772fc438cbefdd253b2442da74d653dc135fefbc`

### 解包与精简
- `tools/extract_minimal.sh`：解出 bootstrap linker + servicemanager + sh + lib64
- `tools/package_assets.py`：依赖闭包分析，产出 **tiny rootfs：11MB / 27 文件 → tar.gz 3.9MB**
- 关键发现：`servicemanager` 的 PT_INTERP 是 `/system/bin/bootstrap/linker64`（static-pie，无依赖，可独立执行）

### 本机 aarch64 验证（tests/guest_elf_test.sh）全部通过
```
[OK] 客体 linker 解析 servicemanager 全部 19 个依赖库
[OK] servicemanager ELF 加载并运行（无链接错误）
[OK] 客体 mksh 执行 echo 内建命令输出 GUEST_SHELL_OK
[OK] Android 版 shim 被客体 linker 加载（与客体 Bionic 兼容）
```

### 技术边界发现
- 客体 linker 内部用 syscall 直接 open，不走 libc 符号 → shim **无法拦截 linker 自身的库搜索路径**
- 解决：给客体 linker 传**宿主绝对路径**的 `LD_LIBRARY_PATH`；shim 负责客体 libc 加载后的运行期路径访问
- 客体 ELF 加载后，其内部 `open("/system/...")` 由 shim 自动重定向（需真机验证）

### APK 交付
`build-manual/Keal-VM-signed.apk`（4.0MB）包含：
- `assets/guest_rootfs.tar.gz`（3.9MB tiny rootfs）
- `assets/libguestshim.so`（21KB Android 版 shim）
- `assets/guest_manifest.txt`（27 文件校验清单）
- `lib/arm64-v8a/libkeal_vm.so`（42KB，含解包器 vm_unpack.c + ELF 执行器）

首次启动点「启动客体」时，native `vm_unpack.c` 用 AAssetManager + zlib 把 tiny rootfs 解包到 `files/guest/rootfs`。「ELF测试」按钮探测并用客体 linker 执行 servicemanager。

## 代码状态
- `vm_unpack.c`：AAssetManager + zlib 流式 gunzip + tar 解析（NDK 编译通过）
- `vm_elf.{h,c}`：ELF 头校验 + `execve(linker64, elf)` 执行器
- `vm_jni_elf.c`：JNI 探测/执行接口
- `GuestRuntime` / `MainActivity`：新增 assets 解包、ELF 测试按钮
- 全部集成进 `build_manual.sh` 与 CMakeLists
