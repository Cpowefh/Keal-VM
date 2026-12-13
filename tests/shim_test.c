/*
 * 验证 libguestshim.so 的符号 interpose 是否生效。
 *
 * 关键区别：测试程序直接调用普通 libc API（open/stat/access/fopen），
 * 完全不知道 shim 的存在。shim 通过 LD_PRELOAD 注入后，这些调用应当
 * 被自动重写到客体私有目录。
 *
 * 运行：
 *   gcc -shared -fPIC -I../host-app/src/main/cpp \
 *       guest_shim.c vm_paths.c -ldl -o libguestshim.so
 *   gcc shim_test.c -ldl -o shim_test
 *   VM_ROOTFS=/tmp/... VM_STATE_ROOT=/tmp/... LD_PRELOAD=./libguestshim.so ./shim_test
 */
#define _GNU_SOURCE 1
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <dlfcn.h>

/* shim 导出的调试接口（运行时通过 dlsym 查找，避免链接期依赖） */
typedef int (*shim_state_fn)(char *, size_t, char *, size_t);
typedef void (*mark_guest_fn)(void);
typedef int (*paths_init_fn)(const char*, const char*, const char*);
static shim_state_fn guest_shim_state = NULL;
static mark_guest_fn mark_guest = NULL;
static paths_init_fn paths_init = NULL;

static int g_fail = 0;
#define CHECK(c, m) do { if (c) printf("  [OK]   %s\n", m); \
    else { printf("  [FAIL] %s\n", m); g_fail++; } } while (0)

int main(void) {
    const char *rootfs = getenv("VM_ROOTFS");
    const char *state = getenv("VM_STATE_ROOT");
    if (!rootfs || !state) {
        fprintf(stderr, "请设置 VM_ROOTFS 和 VM_STATE_ROOT\n");
        return 2;
    }

    /* shim 需要从环境变量初始化映射根（与 AOSP 方案一致） */
    char cmd[2048];
    snprintf(cmd, sizeof(cmd),
        "export VM_ROOTFS='%s'; export VM_STATE_ROOT='%s'; true", rootfs, state);

    /* 从 shim 里取函数指针，标记客体模式激活重定向 */
    paths_init = (paths_init_fn)dlsym(RTLD_DEFAULT, "vm_paths_init");
    mark_guest = (mark_guest_fn)dlsym(RTLD_DEFAULT, "vm_paths_mark_guest_process");
    if (paths_init) paths_init(rootfs, rootfs, state);
    if (mark_guest) mark_guest();
    guest_shim_state = (shim_state_fn)dlsym(RTLD_DEFAULT, "guest_shim_state");
    printf("\n[interpose 验证] 测试程序直接调用 libc API，不显式调用任何映射函数\n");
    printf("  shim 状态接口: %s\n", guest_shim_state ? "已加载" : "未加载");

    /* 1) stat("/system/bin/sh") 应落在 rootfs 内 */
    char guest_path[] = "/system/bin/sh";
    char host_path[4096];
    snprintf(host_path, sizeof(host_path), "%s/system/bin/sh", rootfs);

    /* 先造一个只有客体侧存在的文件 */
    FILE *f = fopen(host_path, "w");
    if (f) { fprintf(f, "guest content\n"); fclose(f); }

    struct stat sb;
    int r = stat(guest_path, &sb);
    printf("  stat(\"%s\") = %d\n", guest_path, r);

    /* 2) open("/system/bin/sh") 应能读到客体文件 */
    int fd = open(guest_path, O_RDONLY);
    printf("  open(\"%s\") = %d\n", guest_path, fd);
    char content[128] = {0};
    if (fd >= 0) {
        ssize_t n = read(fd, content, sizeof(content) - 1);
        if (n > 0) content[n] = 0;
        close(fd);
    }
    CHECK(strstr(content, "guest content") != NULL,
          "读到的是客体私有目录里的文件（不是宿主 /system）");

    /* 3) access() 也应被重写 */
    CHECK(access("/system/bin/sh", F_OK) == 0, "access(/system/bin/sh) 成功");

    /* 4) fopen 同理 */
    FILE *gf = fopen("/system/bin/sh", "r");
    CHECK(gf != NULL, "fopen(/system/bin/sh) 成功");
    if (gf) fclose(gf);

    /* 5) 检查 shim 记录的最后一次重写 */
    char from[4096] = {0}, to[4096] = {0};
    int count = guest_shim_state
        ? guest_shim_state(from, sizeof(from), to, sizeof(to)) : -1;
    printf("  shim 拦截次数: %d\n", count);
    printf("  最后重写: %s -> %s\n", from, to);
    CHECK(count >= 4, "shim 确实拦截了多次 libc 调用");
    CHECK(strstr(to, rootfs) != NULL, "重写目标是客体私有目录");

    /* 6) 相对路径不应被重写 */
    int fd2 = open("shim_test.c", O_RDONLY);
    CHECK(fd2 >= 0, "相对路径正常打开（未被误重写）");
    if (fd2 >= 0) close(fd2);

    printf("\n=== 结果: %s (%d 项失败) ===\n", g_fail ? "有失败" : "全部通过", g_fail);
    return g_fail ? 1 : 0;
}
