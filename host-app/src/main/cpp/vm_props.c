// Keal-VM - private property area (prototype)
#include "vm_props.h"

#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>

/* 直接用 syscall 读文件，绕过 guest shim 的路径 interpose。
 * 宿主自身读写客体配置文件时必须绕过重定向。 */
#include <sys/syscall.h>

static FILE *host_fopen_direct(const char *path, const char *mode) {
    /* 简单实现：只读模式用 raw openat + fdopen */
    int flags = O_RDONLY | O_CLOEXEC;
    if (strchr(mode, '+')) flags = O_RDWR | O_CLOEXEC;
    int fd = (int)syscall(SYS_openat, -100 /* AT_FDCWD */, path, flags, 0);
    if (fd < 0) return NULL;
    return fdopen(fd, strchr(mode, '+') ? "r+" : "r");
}

typedef struct { char key[VM_PROP_KEY]; char val[VM_PROP_VAL]; int used; } prop_t;

static prop_t g_props[VM_PROP_MAX];
static char g_dir[512];

int vm_props_init(const char *state_root) {
    memset(g_props, 0, sizeof(g_props));
    if (!state_root) return -1;
    snprintf(g_dir, sizeof(g_dir), "%s/props", state_root);
    char cmd[768];
    snprintf(cmd, sizeof(cmd), "mkdir -p '%s'", g_dir);
    if (system(cmd) != 0) return -1;
    return 0;
}

static prop_t *find(const char *key) {
    for (int i = 0; i < VM_PROP_MAX; i++)
        if (g_props[i].used && strcmp(g_props[i].key, key) == 0) return &g_props[i];
    return NULL;
}

int vm_props_set(const char *key, const char *value) {
    if (!key || !*key) return -1;
    prop_t *p = find(key);
    if (!p) {
        for (int i = 0; i < VM_PROP_MAX; i++)
            if (!g_props[i].used) { p = &g_props[i]; p->used = 1; break; }
    }
    if (!p) return -1;
    snprintf(p->key, sizeof(p->key), "%s", key);
    snprintf(p->val, sizeof(p->val), "%s", value ? value : "");
    return 0;
}

const char *vm_props_get(const char *key) {
    prop_t *p = find(key);
    return p ? p->val : "";
}

int vm_props_load(const char *file) {
    /* 用 raw syscall 打开，避免被 guest shim 重映射 */
    FILE *f = host_fopen_direct(file, "r");
    if (!f) return -1;
    char line[512];
    while (fgets(line, sizeof(line), f)) {
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        char *k = line, *v = eq + 1;
        while (*k == ' ' || *k == '\t') k++;
        char *end = k + strlen(k);
        while (end > k && (end[-1] == ' ' || end[-1] == '\t')) *--end = 0;
        end = v + strlen(v);
        while (end > v && (end[-1] == '\n' || end[-1] == '\r')) *--end = 0;
        if (*k) vm_props_set(k, v);
    }
    fclose(f);
    return 0;
}

int vm_props_dump(char *out, int out_len) {
    int n = 0;
    for (int i = 0; i < VM_PROP_MAX; i++) {
        if (!g_props[i].used) continue;
        n += snprintf(out + n, out_len - n, "[%s]=[%s]\n", g_props[i].key, g_props[i].val);
        if (n >= out_len - 1) break;
    }
    return n;
}
