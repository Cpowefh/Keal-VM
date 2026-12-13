// Keal-VM - guest init prototype
#include "vm_guest.h"
#include "vm_paths.h"
#include "vm_props.h"
#include "vm_binder.h"

#include <unistd.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <signal.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <time.h>

#define VM_MAX_PROCS 16

typedef struct {
    const char *name;
    const char *exec_path;   // 客体视角路径
} vm_proc_desc_t;

// 模拟 AOSP 早期启动序列里的关键进程
static const vm_proc_desc_t g_manifest[] = {
    { "servicemanager", "/system/bin/servicemanager" },
    { "hwservicemanager", "/system/bin/hwservicemanager" },
    { "vndservicemanager", "/vendor/bin/vndservicemanager" },
    { "zygote", "/system/bin/app_process64" },
    { "surfaceflinger", "/system/bin/surfaceflinger" },
    { "netd", "/system/bin/netd" },
    { "logd", "/system/bin/logd" },
};
static const int g_manifest_n = (int)(sizeof(g_manifest) / sizeof(g_manifest[0]));

static pid_t g_pids[VM_MAX_PROCS];
static int g_pid_n = 0;
static int g_listen_fd = -1;
static void (*g_on_log)(const char *) = NULL;

static void vlog(const char *fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (g_on_log) g_on_log(buf);
    fprintf(stderr, "[keal_vm] %s\n", buf);
}

// 客体侧进程主体：直接调用 libc API 访问客体路径，
// 由 guest shim 自动重定向到私有目录（阶段 2 验证点）
static void guest_proc_main(const char *name, const char *guest_exec) {
    // 注意：这里传的是客体绝对路径，不是宿主路径。
    // shim 通过符号 interpose 在 libc 内部完成重写，调用方无需感知。
    FILE *f = fopen(guest_exec, "r");
    if (f) fclose(f);

    int fd = vm_binder_guest_connect(vm_paths_rootfs()[0] ? getenv("VM_STATE_ROOT") : NULL);
    if (fd >= 0) {
        char msg[256];
        int n = snprintf(msg, sizeof(msg), "hello from %s", name);
        vm_binder_send(fd, msg, n);
        vm_binder_close(fd);
    }

    for (;;) pause();
}

static int spawn(const char *name, const char *guest_exec) {
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        setsid();
        /* 子进程内激活 shim：宿主 App 主进程不受影响 */
        vm_paths_mark_guest_process();
        guest_proc_main(name, guest_exec);
        _exit(0);
    }
    if (g_pid_n < VM_MAX_PROCS) g_pids[g_pid_n++] = pid;
    return 0;
}

int vm_guest_boot(const vm_guest_cfg_t *cfg) {
    if (!cfg || !cfg->rootfs) return -1;
    g_on_log = cfg->on_log;

    if (vm_paths_init(cfg->rootfs, cfg->rootfs, cfg->state_root) != 0) return -1;
    vlog("rootfs=%s", vm_paths_rootfs());

    if (vm_props_init(cfg->state_root) != 0) return -1;
    vm_props_set("ro.build.version.sdk", "35");
    vm_props_set("ro.build.version.release", "15");
    vm_props_set("ro.product.cpu.abi", "arm64-v8a");
    vm_props_set("sys.boot_completed", "0");
    vm_props_set("ro.keal_vm.guest", "a15-min");
    if (cfg->prop_file) vm_props_load(cfg->prop_file);

    char dump[4096];
    vm_props_dump(dump, sizeof(dump));
    vlog("props:\n%s", dump);

    g_listen_fd = vm_binder_host_init(cfg->state_root);
    if (g_listen_fd < 0) vlog("binder host init failed");

    for (int i = 0; i < g_manifest_n; i++) {
        if (spawn(g_manifest[i].name, g_manifest[i].exec_path) != 0)
            vlog("spawn %s failed", g_manifest[i].name);
        else
            vlog("started %s (%s)", g_manifest[i].name, g_manifest[i].exec_path);
    }

    // 接收客体握手
    for (int i = 0; i < 8; i++) {
        int fd = vm_binder_host_accept(g_listen_fd, 500);
        if (fd < 0) break;
        char buf[256];
        int n = vm_binder_recv(fd, buf, sizeof(buf) - 1);
        if (n > 0) { buf[n] = 0; vlog("bridge: %s", buf); }
        vm_binder_close(fd);
    }

    vm_props_set("sys.boot_completed", "1");
    vlog("sys.boot_completed=1, procs=%d", g_pid_n);

    char ready[VM_MAX_PATH];
    snprintf(ready, sizeof(ready), "%s/ready", cfg->state_root);
    FILE *rf = fopen(ready, "w");
    if (rf) { fprintf(rf, "boot_completed=1\nprocs=%d\n", g_pid_n); fclose(rf); }
    return 0;
}

void vm_guest_shutdown(void) {
    for (int i = 0; i < g_pid_n; i++) {
        kill(g_pids[i], SIGTERM);
        waitpid(g_pids[i], NULL, 0);
    }
    g_pid_n = 0;
    if (g_listen_fd >= 0) { vm_binder_close(g_listen_fd); g_listen_fd = -1; }
}

int vm_guest_proc_count(void) { return g_pid_n; }
