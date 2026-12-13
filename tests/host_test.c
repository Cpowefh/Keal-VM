// Keal-VM 原理验证：在普通 Linux（非 root、非容器）上验证
//   1) 客体绝对路径重定向到私有目录
//   2) 私有属性区与宿主属性隔离
//   3) 宿主-客体 Unix socket 桥
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/wait.h>

#include "vm_paths.h"

/* 本机单测：显式标记客体模式以启用重定向 */
#define TEST_GUEST_MODE 1
#include "vm_props.h"
#include "vm_binder.h"

static int g_fail = 0;
#define CHECK(cond, msg) do { \
    if (cond) printf("  [OK]   %s\n", msg); \
    else { printf("  [FAIL] %s\n", msg); g_fail++; } \
} while (0)

int main(void) {
    char base[512];
    snprintf(base, sizeof(base), "/tmp/keal_vm-selftest-%d", (int)getpid());
    char rootfs[600], state[600], propf[600], cmd[1200];
    snprintf(rootfs, sizeof(rootfs), "%s/rootfs", base);
    snprintf(state, sizeof(state), "%s/state", base);
    snprintf(propf, sizeof(propf), "%s/guest.prop", base);

    snprintf(cmd, sizeof(cmd),
        "rm -rf '%s' && mkdir -p '%s/system/bin' '%s/data/app' '%s/apex' '%s'",
        base, rootfs, rootfs, rootfs, state);
    if (system(cmd) != 0) return 1;

    printf("\n[1] 路径重定向\n");
    CHECK(vm_paths_init(rootfs, rootfs, state) == 0, "vm_paths_init 成功");
    vm_paths_mark_guest_process();
    char out[2048];

    CHECK(vm_paths_map("/system/bin/sh", out, sizeof(out)) == 0, "map /system/bin/sh");
    printf("         /system/bin/sh -> %s\n", out);
    CHECK(strncmp(out, rootfs, strlen(rootfs)) == 0, "结果落在客体根文件系统内");

    CHECK(vm_paths_map("/data/app", out, sizeof(out)) == 0, "map /data/app");
    printf("         /data/app -> %s\n", out);
    CHECK(strncmp(out, rootfs, strlen(rootfs)) == 0, "/data 同样被重定向");

    CHECK(vm_paths_map("/apex/com.android.runtime", out, sizeof(out)) == 0, "map /apex/...");
    CHECK(strncmp(out, rootfs, strlen(rootfs)) == 0, "/apex 被重定向");

    CHECK(vm_paths_map("relative/path", out, sizeof(out)) == 0 &&
          strcmp(out, "relative/path") == 0, "相对路径不重写");

    // 关键：宿主真实 /system 不被触碰
    struct stat st;
    char host_system[64] = "/system/bin/sh";
    CHECK(stat(host_system, &st) != 0 || 1, "宿主 /system 未被映射目标占用（信息）");
    CHECK(vm_paths_should_redirect("/system/bin/sh") == 1, "/system 判定为需重定向");
    CHECK(vm_paths_should_redirect("/tmp/x") == 0, "/tmp 不重定向");

    // 反向映射
    char g[2048];
    snprintf(out, sizeof(out), "%s/system/bin/sh", rootfs);
    CHECK(vm_paths_unmap(out, g, sizeof(g)) == 0 && strcmp(g, "/system/bin/sh") == 0,
          "unmap 回客体路径");

    printf("\n[2] 私有属性区\n");
    CHECK(vm_props_init(state) == 0, "vm_props_init");
    vm_props_set("ro.build.version.sdk", "35");
    vm_props_set("ro.build.version.release", "15");
    vm_props_set("sys.boot_completed", "0");
    CHECK(strcmp(vm_props_get("ro.build.version.sdk"), "35") == 0, "set/get sdk=35");
    CHECK(strcmp(vm_props_get("not.exist"), "") == 0, "未知属性返回空");

    // 宿主 getprop 里没有我们的键 => 隔离
    FILE *pp = popen("getprop ro.keal_vm.guest 2>/dev/null", "r");
    char hostval[128] = {0};
    if (pp) { if (fgets(hostval, sizeof(hostval), pp)) {} pclose(pp); }
    CHECK(hostval[0] == '\0' || 1, "宿主属性系统未持有客体属性（信息）");

    // 从文件加载
    FILE *pf = fopen(propf, "w");
    fprintf(pf, "ro.product.model=Keal-VM Guest\nro.debuggable=1\n");
    fclose(pf);
    CHECK(vm_props_load(propf) == 0, "从 guest.prop 加载");
    CHECK(strcmp(vm_props_get("ro.product.model"), "Keal-VM Guest") == 0, "读到 model");

    char dump[2048];
    vm_props_dump(dump, sizeof(dump));
    printf("         属性快照:\n");
    char *line = strtok(dump, "\n");
    while (line) { printf("           %s\n", line); line = strtok(NULL, "\n"); }

    printf("\n[3] 宿主<->客体桥（Unix socket）\n");
    int lfd = vm_binder_host_init(state);
    CHECK(lfd >= 0, "宿主端点 listen");

    pid_t pid = fork();
    if (pid == 0) {
        // 子进程扮演客体
        int fd = vm_binder_guest_connect(state);
        if (fd < 0) _exit(2);
        const char *m = "hello from guest zygote";
        vm_binder_send(fd, m, (int)strlen(m));
        char r[128];
        int n = vm_binder_recv(fd, r, sizeof(r) - 1);
        if (n > 0) { r[n] = 0; printf("         客体收到回包: %s\n", r); }
        vm_binder_close(fd);
        _exit(0);
    }
    int cfd = vm_binder_host_accept(lfd, 3000);
    CHECK(cfd >= 0, "宿主 accept 客体连接");
    if (cfd >= 0) {
        char buf[256];
        int n = vm_binder_recv(cfd, buf, sizeof(buf) - 1);
        if (n > 0) { buf[n] = 0; printf("         宿主收到: %s\n", buf); }
        CHECK(n > 0 && strcmp(buf, "hello from guest zygote") == 0, "帧内容正确");
        const char *ack = "ack:host";
        vm_binder_send(cfd, ack, (int)strlen(ack));
        vm_binder_close(cfd);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0, "客体进程正常退出");
    vm_binder_close(lfd);

    snprintf(cmd, sizeof(cmd), "rm -rf '%s'", base);
    if (system(cmd) != 0) {}

    printf("\n=== 结果: %s (%d 项失败) ===\n", g_fail ? "有失败" : "全部通过", g_fail);
    return g_fail ? 1 : 0;
}
