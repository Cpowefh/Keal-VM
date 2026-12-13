// Keal-VM - guest path redirection layer (prototype)
#include "vm_paths.h"

#include <string.h>
#include <stdio.h>

static char g_rootfs[VM_MAX_ROOT];
static char g_host_root[VM_MAX_ROOT];
static char g_state_root[VM_MAX_ROOT];
static char g_host_sandbox[VM_MAX_ROOT];  // 宿主私有目录前缀（不参与客体重定向）
static int g_ready = 0;
static int g_guest_process = 0;  // 仅客体子进程为 1；宿主 App 主进程为 0

static void copy_str(char *dst, size_t cap, const char *src) {
    if (!src) { dst[0] = 0; return; }
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = 0;
}

static void strip_trailing_slash(char *s) {
    size_t n = strlen(s);
    while (n > 1 && s[n - 1] == '/') s[--n] = 0;
}

int vm_paths_init(const char *rootfs, const char *host_root, const char *state_root) {
    copy_str(g_rootfs, sizeof(g_rootfs), rootfs);
    copy_str(g_host_root, sizeof(g_host_root), host_root);
    copy_str(g_state_root, sizeof(g_state_root), state_root);
    strip_trailing_slash(g_rootfs);
    strip_trailing_slash(g_host_root);
    strip_trailing_slash(g_state_root);
    if (!g_rootfs[0]) return -1;

    /* 推导宿主沙箱前缀：rootfs 的父目录，即 <files>/guest。
     * 宿主自己访问 guest 子目录时不应被客体映射误伤。 */
    size_t rl = strlen(g_rootfs);
    size_t cut = rl;
    while (cut > 0 && g_rootfs[cut - 1] != '/') cut--;
    if (cut > 1) cut--;  // 去掉 rootfs 这一级，保留 .../guest
    if (cut > 0 && cut < sizeof(g_host_sandbox)) {
        memcpy(g_host_sandbox, g_rootfs, cut);
        g_host_sandbox[cut] = 0;
    }
    g_ready = 1;
    return 0;
}

int vm_paths_should_redirect(const char *p) {
    if (!p || p[0] != '/') return 0;
    // 需要重定向的客体顶层目录（真实 AOSP 里都是 rootfs 内路径）
    static const char *roots[] = {
        "/system", "/vendor", "/product", "/system_ext", "/odm",
        "/data", "/apex", "/linkerconfig", "/init.rc", "/default.prop",
        "/metadata", "/mnt/vendor", NULL
    };
    for (int i = 0; roots[i]; i++) {
        size_t n = strlen(roots[i]);
        if (strncmp(p, roots[i], n) == 0 && (p[n] == 0 || p[n] == '/')) return 1;
    }
    return 0;
}

int vm_paths_map(const char *guest_path, char *out, size_t out_len) {
    /* 宿主进程永不重定向：shim 完全透传，避免干扰宿主 App。 */
    if (!g_ready || !g_guest_process || !guest_path) return -1;
    if (guest_path[0] != '/') {  // 相对路径原样返回
        copy_str(out, out_len, guest_path);
        return 0;
    }
    /* 宿主沙箱内的真实路径（如 guest.prop、state/ 内的文件）不参与重定向。
     * 否则宿主自己用 fopen 读写客体配置时会被 shim 误伤。 */
    if (g_host_sandbox[0]) {
        size_t sn = strlen(g_host_sandbox);
        if (strncmp(guest_path, g_host_sandbox, sn) == 0 &&
            (guest_path[sn] == 0 || guest_path[sn] == '/')) {
            copy_str(out, out_len, guest_path);
            return 0;
        }
    }
    // 已经是宿主 rootfs 下的路径：不重复拼接
    size_t rn = strlen(g_rootfs);
    if (strncmp(guest_path, g_rootfs, rn) == 0 &&
        (guest_path[rn] == 0 || guest_path[rn] == '/')) {
        copy_str(out, out_len, guest_path);
        return 0;
    }
    const char *base = vm_paths_should_redirect(guest_path) ? g_rootfs : g_state_root;
    size_t bn = strlen(base);
    if (bn + strlen(guest_path) + 1 >= out_len) return -1;
    memcpy(out, base, bn);
    memcpy(out + bn, guest_path, strlen(guest_path) + 1);
    return 0;
}

int vm_paths_unmap(const char *host_path, char *out, size_t out_len) {
    if (!g_ready || !host_path) return -1;
    size_t rn = strlen(g_rootfs);
    if (strncmp(host_path, g_rootfs, rn) != 0) return -1;
    copy_str(out, out_len, host_path + rn);
    return 0;
}

const char *vm_paths_rootfs(void) { return g_rootfs; }

void vm_paths_mark_guest_process(void) { g_guest_process = 1; }
void vm_paths_unmark_guest_process(void) { g_guest_process = 0; }
int vm_paths_is_guest_process(void) { return g_guest_process; }
