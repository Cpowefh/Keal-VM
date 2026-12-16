# 阶段 4：完整 Android 启动 —— 路径 B 探索

## 2026-12-01 最新进展：v9 真机到达真实 framework 初始化及私有 Binder 保护门

用户于 2026-12-01 20:36:08（GMT+08:00）导出的完整诊断确认：真实 app_process PID19010 以 UID/EUID10352 运行，AndroidRuntime::startReg 返回 0；完整注册后通过真实 framework JNI 读到 property SDK35、Build SDK35。该进程随后由保护门主动退出 122（原始 wait 状态31232），没有超时、监督器 SIGKILL 或取消。宿主 App PID18671 的 /proc/status 显示 UID10352、CapEff0、Seccomp2；该状态不是客体 PID 的独立 /proc 快照。真机结果排除了仅工作区 proot UID0 可达的误判。

这验证了 framework 初始化阶段，不是完整系统启动；独立核心/属性/时钟段仍分别来自 v5/v7/v8，并非 v9 本次重跑。设备证据见 `diagnostics/full-boot-20261201/device-v9-result.json`。已另存 `baseline/VerseMini-v9-device-framework-boundary.apk`，没有改动源码或重打 APK。

用户选择继续原生兼容路线，不引入 QEMU、独立内核、Docker 或容器。v9 新增 `完整启动链（实验）`，直接调用原始 app_process64，目标入口为 com.android.server.SystemServer；不再用测试 dex 代替整套 framework。

镜像原始 derive_classpath 解析原始 classpaths.pb，得到有序的 44 个 bootclasspath JAR 和 13 个 SystemServer classpath JAR。全量引导资源与旧 ART 根目录分离；原始 ELF 不改写。实际 APK 资源的生产启动器集成已到达真实 AndroidRuntime::startReg，返回 0；之后调用真实 framework JNI，property SDK 和 Build.VERSION.SDK_INT 均读到原始客体文件的 35。随后进程真实退出 122，报告 BLOCKED_PRIVATE_BINDER：私有 Binder 后端尚未实现，适配器拒绝打开宿主 Binder。这是主动保护门，不是完整系统启动成功，也没有证明 SystemServer.main 已进入。

启动层新增只读 native 属性快照与协作式路径映射；记录布局、long value 与 callback serial 已用原始 bionic 回调验证。只追加明确的解释执行 profile 覆盖 dalvik.vm.usejit=false，不伪造 SDK/UID/能力/boot_completed。它不是完整属性服务、完整 bionic 属性区域替换，也不是防恶意原生代码的安全沙箱。工作区 proot UID0 不能当成真机普通 App 权限证明。

资源包含 2198 个常规文件，解压 690013839 字节，压缩 306310158 字节。新解包器在 96MiB 地址空间限制下完整解包，独立工具峰值 RSS1948KiB；不再整包解压到内存。归档安全、哈希/回滚/取消、进程组超时/取消/假成功拒绝和四组独立日志导出测试通过。原 ART/属性/时钟三项从新 APK 回归均通过；三份测试 DEX、旧资源包及已有客体原生库与 v8 逐字节一致。

最终 APK 与签名、原始日志和验收标志见 `diagnostics/full-boot-20261201/verification.json`。v8 已保存在该目录 baseline 下。下一实质阻塞是私有 Binder/服务管理后端。

**v9 真机已验证到上述 framework/Binder 保护门边界。SystemServer、Zygote 专用启动/权限分离、系统服务和桌面均未验证就绪，full_Android_boot_verified=false。不能把整套 JNI 注册完成或进程退出码当作完整 Android 启动。**

## 2026-12-01 已验证基线：v8 SystemClock JNI 真机通过

用户完整导出（2026-12-01 17:57:22 GMT+08:00）确认 PID22352 正常退出 0，ABI/哈希校验与全部时钟标志通过；休眠 elapsed/uptime 增量 201/202ms、线程 CPU 增量 0ms，忙循环 CPU/参考增量均为 51ms。设备证据记录为 diagnostics/clock-jni-20261130/device-v8-result.json。

新增 `SystemClock测试` 和独立 ClockProbe.dex，日志保留在 clock-test/，不覆盖核心或属性测试。新模块仅注册 uptimeMillis、elapsedRealtime、elapsedRealtimeNanos、currentThreadTimeMillis 四个时钟 native，分别读取真实 MONOTONIC、BOOTTIME、线程 CPU 内核时钟。实际客体 framework.jar 的 DEX（classes3.dex）已确认四项均为 CriticalNative ()J；启动前用文件 SHA-256 与生成的 ABI 说明核对，拒绝错配。

新时钟桥是独立模块，调用链经过未修改的 v7 属性桥再进入原始客体 VM 创建函数。v7 属性桥二进制、原始客体 ELF/诊断库、HelloGuest.dex、FrameworkProbe.dex 及整个资源压缩包都经逐字节比较保持不变，资源版本仍为 v7。

对实际 v8 APK 的三条生产启动器路径做本地集成：核心 ART、属性 JNI、SystemClock 均 PASSED。时钟进程退出 0，完整输出 HELLO_GUEST_CLOCK_OK；单调性、单位、休眠增量及线程 CPU 检查通过。本次休眠 elapsed 增量 200ms、uptime 增量 201ms、线程 CPU 增量 0ms（毫秒精度）；忙循环线程 CPU 增加 38ms、参考墙钟增加 44ms。

反向测试：不注册时钟 JNI 则退出 31；注入内核时钟读取失败则真实退出 124，不伪造零值且不误报超时。ABI/哈希错配拒绝和三组日志隔离测试通过，故障注入库没有打进 APK。完整结果见 `diagnostics/clock-jni-20261130/verification.json`；已保存 v7 已验证 APK 供回退。

**v8 本项时钟真机验证已通过；独立核心/属性段仍分别来自 v5/v7，不能当作 v8 新回归。Thread.sleep 测试不等于真实设备深度休眠测试。当前只覆盖四个时钟方法，不代表 Looper/Handler、Binder/Parcel、完整 AndroidRuntime 或完整 Android 启动。**

## 2026-11-30 已验证基线：v7 最小只读属性 JNI 桥真机通过

用户于 2026-11-30 21:03:23（GMT+08:00）导出的完整诊断确认：v7 framework PID 21456 退出 0，精确输出 `HELLO_GUEST_FRAMEWORK_OK`；属性 JNI 与类型/缺省值检查通过，property SDK 与 Build.VERSION.SDK_INT 均为 35，Build.MODEL 为 redroid15_arm64_only。来源记录是客体 system/build.prop 第 31 行；日志列出 4 个只读 native、7 份源文件、269 条属性（含 9 条别名），启动映射采样 16 个对象 outside=0。完整结构化证据见 `diagnostics/property-jni-20261130/device-v7-result.json`。

用户 v6 真机日志已确认 `SystemProperties.native_get(String,String)` 未注册，PID 21006 退出 21；包内旧的核心成功记录来自 v5，并非 v6 本次重跑。证据已记录到 `diagnostics/framework-probe-20261130/device-v6-result.json`。

v7 新增独立的客体启动桥，只在 framework 子进程预加载。在真实客体 `JNI_CreateJavaVM` 成功返回后，为 `android.os.SystemProperties` 注册 4 个按 key 只读的 string/int/long/boolean native 方法。数据来自原样打包的 7 份客体 build.prop，含有明确文件/行号来源；没有写死 SDK35，也不回退读取宿主属性。产品、ABI、fingerprint 只做有来源的窄范围别名复制。

对实际新 APK 的 dex、库及资源进行本地验收：核心 ART 回归仍通过；framework 测试退出 0，读到 property SDK=35、Build.VERSION.SDK_INT=35、Build.MODEL=redroid15_arm64_only，类型与缺省值检查通过，输出精确 `HELLO_GUEST_FRAMEWORK_OK`，生产启动器报告 `FRAMEWORK_SMOKE_TEST PASSED`。禁用桥会恢复退出 21；把测试副本 SDK 改成 34 后 JNI 实际读到 34，并以退出 23 拒绝成功；缺少源文件清单时退出 125，均无宿主回退。

应用和资源标识为 `20261130-property-jni-v7`，原 HelloGuest.dex、客体 ELF 和诊断库未改；v6 APK 已保存在 `diagnostics/property-jni-20261130/baseline/`。新日志附带原始属性来源清单及 system/build.prop。最终 APK 校验与原始输出见该诊断目录的 `verification.json`。

**v7 本项属性 JNI 真机测试已通过，但包内独立核心 ART 段仍为 v5/PID16998 历史记录，未视作 v7 核心本次重跑。此桥仅是 Java SystemProperties 的进程内只读文件快照，不是全套 AndroidRuntime JNI，不实现属性写入/回调/handle API/属性服务；其他 native 库的 bionic 属性接口未被重定向。SystemServer、Binder 服务、图形与完整 Android 启动仍未验证。**

## 2026-11-30 v6 历史阶段：新增独立 Framework/JNI 测试

界面新增 `Framework/JNI测试`，原 `ART测试` 保留纯核心 HelloGuest。两个测试使用独立 dex、独立日志目录，并在导出文件中分别保留最近一次结果。v5 已验证的 HelloGuest.dex、整个 ART 资源压缩包、客体可执行文件和诊断库均与已保存基线逐字节一致。

对实际 v6 APK 解出的库与 dex 做本地回归：核心 ART 仍为退出 0 + `HELLO_GUEST_ART_OK`；新测试能从客体 framework.jar 加载 `android.os.SystemProperties` 和 `Build.VERSION`，但调用 `SystemProperties.native_get(String,String)` 时缺少 native 注册，退出 21，明确报告 **`FRAMEWORK_SMOKE_TEST BLOCKED_JNI`**，不算 framework/JNI 功能通过。此版本只增加诊断，没有伪造属性值，也没有实现 AndroidRuntime JNI 桥。

新 APK 标识为 `20261130-framework-probe-v6`，资源版本仍为 v5。原 v5 已保存到 `diagnostics/framework-probe-20261130/baseline/Keal-VM-v5-known-good.apk`。完整验收记录见该目录上级的 `verification.json`；v6 真机仍待用户测试，下一实现项是客体 SystemProperties 的真实 JNI 注册及属性来源隔离。

## 2026-11-30 已验证基线：v5 真机核心 ART 冒烟测试通过

用户从真机导出的完整诊断包确认：`ART pid=16998 EXIT code=0`，stdout 为精确独立行 `HELLO_GUEST_ART_OK`，最终结论为 `ART_SMOKE_TEST PASSED`。`GUEST_NAMESPACE` 确认私有 linker 配置生效，`GUEST_LINKER_BACKING` 的 device/inode 校验通过，`GUEST_PROVENANCE phase=start ... outside=0` 表明启动加载对象均来自客体路径。本次正常退出，未再出现 v4 的宿主 `libandroidfw.so` 预加载崩溃；映射来源检查的直接观测范围是启动时采样，并非全生命周期跟踪。

这是 Redmi 22101317C / Android 14 真机上的**纯核心 ART/Dex** 成功，证明客体 linker、bionic、libc++、七个核心 JAR、imageless 解释执行和最小 Java 类能在 App 私有运行环境中工作。记录见 `diagnostics/guest-namespace-20261130/device-v5-result.json`。

下一步才进入 AndroidRuntime/framework 阶段：先测试一个引用 `android.os.Build.VERSION.SDK_INT` 的最小 DEX，验证 framework JAR 与 JNI；目前尚未实现 AndroidRuntime JNI 注册桥、SystemServer、Binder 服务、图形或完整 Android 启动。下方 v5 工作区测试和 v3/v4 历史描述均不覆盖本段真机结论。

## 2026-11-30 工作区验证：v5 真实 DEX 测试通过

用户提供的 v4 完整日志定位到：NativeLoader 预加载 `libandroid.so` 时拉入宿主 `/system/lib64/libandroidfw.so`，随后缺少 `String8::appendPath` 符号。v5 使用原始客体 linker 支持的私有 `LD_CONFIG_FILE`，将动态链接命名空间的搜索目录限定在客体文件中，并验证唯一的 `keal_vm_guest` 导出命名空间确实存在。纯 ART 核心测试不再提前加载尚未提供的图形/媒体/框架 NDK 库；完整公共库列表另行原样保留，没有补假符号。

**对实际新 APK 解出的原始客体 ELF 和资源进行测试：`--list`、`-help`、完整 HelloGuest 三项均退出 0；stdout 为精确的 `HELLO_GUEST_ART_OK`。生产 C 启动器及配置写入逻辑的 JNI 测试替身集成测试也通过。** 启动时已检查映射来源；Bionic 自身的合成 linker 路径标签通过实际映射的设备号与 inode 校验，不视作宿主库路径白名单。

APK 构建标识及资源版本为 `20261130-guest-namespace-v5`，已验证签名与上一版一致。完整日志导出继续保留，并附带实际 linker 配置和公共库配置。验证记录见 `diagnostics/guest-namespace-20261130/verification.json`。

**这只是工作区的纯核心 ART/Dex 成功；v5 真机仍待用户验证，framework JNI、SystemServer、Binder 服务和完整 Android 启动均未据此验证。** 以下 v3/v4 描述属于历史阶段，不应覆盖本段新结果。

## 2026-11-30 校正（v3/v4 历史记录）

当前仍是 ART 冒烟测试，**没有验证完整 Android 或 SystemServer 已启动**。界面的七个原型进程与应用自设 `sys.boot_completed` 不能作为完整启动证据。

- 最新真机错误是 `libvcxx.so not found`。已确认启动器的 `LD_LIBRARY_PATH` 缺少 `nativeLibraryDir`；不能据此推断系统强制加载旧 libc++ 或有同名库白名单。
- 新启动器显式传递 guest-only envp，加入安装目录及确定顺序的客体库目录，先执行 `linker --list`；撤销 libc++ 改名及 ELF patch，保留镜像原始二进制。
- 此前只用五个 framework jars 的 bootclasspath 漏掉了 `core-oj.jar` 等实际核心库。现从 ART/Conscrypt/i18n APEX 打包七个真实 core jars，用无镜像解释执行作为独立基线，不把一个 boot image 扩展当作完整主镜像。
- ART payload 独立版本迁移，避免更新 APK 后继续复用旧解包内容。打包器对 ELF 的 `DT_NEEDED` 做客体内传递依赖检查，发现缺库即停止。
- `HelloGuest` 先仅使用核心 Java，不再混入 `android.os.Build` 的 framework/JNI 初始化。ART 成功必须同时满足退出码 0 与精确 stdout 标志 `HELLO_GUEST_ART_OK`。
- 客体原生日志直接捕获到 stderr，完整错误留在 App cache；界面保留错误开头而非只显示堆栈尾部。ART 测试在后台线程执行，无需用户手动抓 adb logcat。
- 历史上对 memfd/SELinux、单个 `-Ximage` 语法和旧 ELF 测试“成功”的推断均不应作为已验证结论。该 dalvikvm 的 help 实际支持冒号分隔的 `-Ximage` 列表；关键是完整匹配的主镜像、扩展与 classpath。`WNOHANG==0` 更不能代表 exec 成功。

本轮源码变更、回归测试、打包及原始日志见 `diagnostics/linker-path-20261130/README.md` 和同目录结果文件。工作区进程与安装后的 App SELinux 环境不同；依赖检查通过不等于真机 ART 成功，更不等于完整 Android 启动。

恢复构建后的最终产物已通过 APK CRC、v3 签名及原签名一致性检查，大小 71.8 MiB。对实际 APK 解出的库和资源测试：`linker --list` 与 `dalvikvm -help` 均通过；完整 DEX 测试仍以 SIGABRT 失败，首个根因是 `Failed to get system namespace for loading libandroid.so`，没有 `HELLO_GUEST_ART_OK`。当前交付是搜索路径/核心资源修正版与诊断包，下一项是客体 NativeLoader 的命名空间配置。

---

以下为早期路线与实验记录，涉及实现状态的旧描述以上方校正及实际测试结果为准。

## 能力探测结论（真机 Redmi 22101317C / Android 14）

```
binder: OPEN OK / hwbinder: OPEN OK        ← 关键：App 可用宿主 binder
binderfs: Permission denied                ← 不能建独立 binder context
CapEff: 0000000000000000                   ← 零 capability
unshare(NEWNS): DENIED                     ← 不能建 mount namespace
```

结论：不能走 init/mount 路线，但**可以走 VerseBox 的路径 B**。

## VerseBox 思路（只理解思路，不照搬代码）

核心洞察：**不启动 init/servicemanager/zygote 原生进程**，而是：

1. 用自建 linker/libc 启动 `dalvikvm64`
2. `dalvikvm64` 直接运行 `A15Boot.main()`，反射调用 `com.android.server.SystemServer.main()`
3. system_server 作为普通 Java 进程在客体 VM 里跑
4. binder 复用宿主 `/dev/binder`（App 能 open），用 `ServiceManager.addService()` 注册服务
5. dalvikvm 缺 `AndroidRuntime::startReg()` 的 JNI 表，用 JNI 桥补
6. 各种 native 服务洞用 Java Binder stub 补

关键：绕开了 mount namespace / SELinux / property 的全部特权要求。

## 我们的实现路线（独立实现）

不需要重编 bionic——客体镜像自带的 linker + libc 已经能用。已验证：

```
[OK] 32/32 APEX 展开成功（zip → ext2 img → debugfs rdump）
[OK] dlopen("libart.so") 成功（关键是 LD_LIBRARY_PATH 加入所有 APEX lib64）
[OK] dalvikvm64 能启动到 JNI 层（不再报 JNIInvocation 失败）
```

### 待解决（真机调试）
- `dalvikvm -Xbootclasspath -Ximage ... HelloGuest` → `Failed to initialize runtime`
  - ART 错误走 logcat，需真机看具体原因
  - 可能是 boot image 与 jar 的对应关系，或 JNI 表缺失
- 后续：`AndroidRuntime::startReg()` JNI 表桥接（VerseBox 用 native 库补）

## 交付（真机调试版）

`build-manual/Keal-VM-signed.apk`（46MB）新增「ART测试」按钮：
- 打包最小 ART 环境（41.7MB）：dalvikvm64 + libart + boot images + framework jars
- 首次启动解包到 rootfs
- 点「ART测试」用客体 linker 跑 `dalvikvm64 -cp HelloGuest.dex HelloGuest`
- stdout/stderr 重定向到文件并显示

**需要真机 logcat 才能推进**：
```bash
adb logcat | grep -iE 'art|dalvik|HelloGuest|Keal-VM'
```

## 长期差距

VerseBox 完整跑通 system_server 依赖数百个文件的长期积累：
- 重编 bionic（路径/property/JNI 根本解决）
- JniRegister.c（959 行，补 JNI 表）
- netd/dnsresolver/apexservice/gatekeeper/wifi/vold 等 Java 服务 stub
- 图形桥（goldfish EGL/GLES/gralloc/HWC）

我们当前是最小可行子集，先验证 ART 能跑 dex，再逐步加 JNI 表与服务 stub。
