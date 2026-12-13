/*
 * Keal-VM Guest Shim - 阶段 2 核心
 *
 * 这是一个 ELF 符号 interposer（LD_PRELOAD 风格）。它导出与 Bionic libc 同名的
 * 路径 API，在调用真正的 libc 实现之前，把客体绝对路径重写到 App 私有目录。
 *
 * 原理依据（来自 AOSP android-15.0.0_r36 bionic 源码分析）：
 *   - libc/bionic/open.cpp:  open/open64/openat/openat64 -> __openat(syscall)
 *   - libc/bionic/stat.cpp:  stat -> fstatat -> syscall
 *   - libc/bionic/faccessat.cpp: faccessat -> __faccessat(syscall)
 *   - libc/bionic/realpath.cpp: realpath -> open -> readlink
 *   - linker/linker.cpp open_library(): dlopen 最终也走 openat
 * 覆盖这些导出符号即可在不重新编译 Bionic 的前提下实现路径重定向。
 *
 * 加载方式：LD_PRELOAD=/data/.../libguestshim.so
 *   （客体进程启动时，动态链接器先解析 shim 的符号）
 */
#define _GNU_SOURCE 1
#define _POSIX_C_SOURCE 200809L

#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include "vm_paths.h"

#define SHIM_MAX_PATH 4096

/* LD_PRELOAD 加载时自动从环境变量初始化路径映射根。
 * 与 AOSP 客体运行时约定一致：VM_ROOTFS / VM_HOST_ROOT / VM_STATE_ROOT。 */
__attribute__((constructor))
static void shim_init(void) {
    const char *rootfs = getenv("VM_ROOTFS");
    const char *host_root = getenv("VM_HOST_ROOT");
    const char *state = getenv("VM_STATE_ROOT");
    if (!rootfs) return;
    vm_paths_init(rootfs, host_root ? host_root : rootfs,
                  state ? state : rootfs);
    /* LD_PRELOAD 场景（客体 linker/sh）：VM_GUEST_PROCESS=1 时自动激活。
     * App 的 System.loadLibrary 不设置该变量，shim 保持透传。 */
    const char *guest = getenv("VM_GUEST_PROCESS");
    if (guest && strcmp(guest, "1") == 0) vm_paths_mark_guest_process();
}

/* ---------- 按需解析真 libc 符号（避免初始化顺序问题） ---------- */
typedef int (*open_fn)(const char*, int, ...);
typedef int (*openat_fn)(int, const char*, int, ...);
typedef int (*fstatat_fn)(int, const char*, struct stat*, int);
typedef int (*fstatat64_fn)(int, const char*, struct stat64*, int);
typedef int (*faccessat_fn)(int, const char*, int, int);
typedef int (*access_fn)(const char*, int);
typedef int (*renameat_fn)(int, const char*, int, const char*);
typedef int (*unlinkat_fn)(int, const char*, int);
typedef int (*mkdirat_fn)(int, const char*, mode_t);
typedef char* (*realpath_fn)(const char*, char*);
typedef FILE* (*fopen_fn)(const char*, const char*);
typedef FILE* (*freopen_fn)(const char*, const char*, FILE*);
typedef int (*stat_fn)(const char*, struct stat*);
typedef int (*stat64_fn)(const char*, struct stat64*);
typedef int (*lstat_fn)(const char*, struct stat*);
typedef int (*lstat64_fn)(const char*, struct stat64*);

static void *sym(const char *name) {
    void *p = dlsym(RTLD_NEXT, name);
    if (!p) {
        /* RTLD_NEXT 在链接器早期可能为 NULL，退回 RTLD_DEFAULT */
        p = dlsym(RTLD_DEFAULT, name);
    }
    return p;
}

/* ---------- 路径重写核心 ---------- */
static const char *rewrite(const char *path, char *buf, size_t cap) {
    if (!path) return NULL;
    if (vm_paths_map(path, buf, cap) != 0) return NULL;
    return buf;
}

/* 记录本次重写，供自检/调试读取 */
static char g_last_original[SHIM_MAX_PATH];
static char g_last_rewritten[SHIM_MAX_PATH];
static volatile int g_rewrite_count = 0;

static void record(const char *from, const char *to) {
    if (!from || !to) return;
    snprintf(g_last_original, sizeof(g_last_original), "%s", from);
    snprintf(g_last_rewritten, sizeof(g_last_rewritten), "%s", to);
    __atomic_add_fetch(&g_rewrite_count, 1, __ATOMIC_RELAXED);
}

/**
 * 客体侧调用：取得 shim 的状态（通过 JNI 暴露给宿主 App 自检）。
 */
int guest_shim_state(char *last_from, size_t from_cap,
                     char *last_to, size_t to_cap) {
    if (last_from && from_cap) snprintf(last_from, from_cap, "%s", g_last_original);
    if (last_to && to_cap) snprintf(last_to, to_cap, "%s", g_last_rewritten);
    return __atomic_load_n(&g_rewrite_count, __ATOMIC_RELAXED);
}

/* ---------- open / openat ---------- */
int open(const char *path, int flags, ...) {
    mode_t mode = 0;
    if (flags & (O_CREAT | O_TMPFILE)) {
        va_list ap;
        va_start(ap, flags);
        mode = (mode_t)va_arg(ap, int);
        va_end(ap);
    }
    char buf[SHIM_MAX_PATH];
    const char *p = rewrite(path, buf, sizeof(buf));
    if (p) { record(path, p); path = p; }
    open_fn real = (open_fn)sym("open");
    if (!real) { errno = ENOSYS; return -1; }
    return real(path, flags, mode);
}

int open64(const char *path, int flags, ...) {
    mode_t mode = 0;
    if (flags & (O_CREAT | O_TMPFILE)) {
        va_list ap;
        va_start(ap, flags);
        mode = (mode_t)va_arg(ap, int);
        va_end(ap);
    }
    char buf[SHIM_MAX_PATH];
    const char *p = rewrite(path, buf, sizeof(buf));
    if (p) { record(path, p); path = p; }
    open_fn real = (open_fn)sym("open64");
    if (!real) real = (open_fn)sym("open");
    if (!real) { errno = ENOSYS; return -1; }
    return real(path, flags, mode);
}

int openat(int dirfd, const char *path, int flags, ...) {
    mode_t mode = 0;
    if (flags & (O_CREAT | O_TMPFILE)) {
        va_list ap;
        va_start(ap, flags);
        mode = (mode_t)va_arg(ap, int);
        va_end(ap);
    }
    char buf[SHIM_MAX_PATH];
    const char *p = rewrite(path, buf, sizeof(buf));
    if (p) { record(path, p); path = p; }
    openat_fn real = (openat_fn)sym("openat");
    if (!real) { errno = ENOSYS; return -1; }
    return real(dirfd, path, flags, mode);
}

int openat64(int dirfd, const char *path, int flags, ...) {
    mode_t mode = 0;
    if (flags & (O_CREAT | O_TMPFILE)) {
        va_list ap;
        va_start(ap, flags);
        mode = (mode_t)va_arg(ap, int);
        va_end(ap);
    }
    char buf[SHIM_MAX_PATH];
    const char *p = rewrite(path, buf, sizeof(buf));
    if (p) { record(path, p); path = p; }
    openat_fn real = (openat_fn)sym("openat64");
    if (!real) real = (openat_fn)sym("openat");
    if (!real) { errno = ENOSYS; return -1; }
    return real(dirfd, path, flags, mode);
}

/* ---------- stat 系列 ---------- */
int stat(const char *path, struct stat *sb) {
    char buf[SHIM_MAX_PATH];
    const char *p = rewrite(path, buf, sizeof(buf));
    if (p) { record(path, p); path = p; }
    stat_fn real = (stat_fn)sym("stat");
    if (!real) { errno = ENOSYS; return -1; }
    return real(path, sb);
}

int stat64(const char *path, struct stat64 *sb) {
    char buf[SHIM_MAX_PATH];
    const char *p = rewrite(path, buf, sizeof(buf));
    if (p) { record(path, p); path = p; }
    stat64_fn real = (stat64_fn)sym("stat64");
    if (!real) real = (stat64_fn)sym("stat");
    if (!real) { errno = ENOSYS; return -1; }
    return real(path, sb);
}

int lstat(const char *path, struct stat *sb) {
    char buf[SHIM_MAX_PATH];
    const char *p = rewrite(path, buf, sizeof(buf));
    if (p) { record(path, p); path = p; }
    lstat_fn real = (lstat_fn)sym("lstat");
    if (!real) { errno = ENOSYS; return -1; }
    return real(path, sb);
}

int lstat64(const char *path, struct stat64 *sb) {
    char buf[SHIM_MAX_PATH];
    const char *p = rewrite(path, buf, sizeof(buf));
    if (p) { record(path, p); path = p; }
    lstat64_fn real = (lstat64_fn)sym("lstat64");
    if (!real) real = (lstat64_fn)sym("lstat");
    if (!real) { errno = ENOSYS; return -1; }
    return real(path, sb);
}

int fstatat(int dirfd, const char *path, struct stat *sb, int flags) {
    char buf[SHIM_MAX_PATH];
    const char *p = rewrite(path, buf, sizeof(buf));
    if (p) { record(path, p); path = p; }
    fstatat_fn real = (fstatat_fn)sym("fstatat");
    if (!real) { errno = ENOSYS; return -1; }
    return real(dirfd, path, sb, flags);
}

int fstatat64(int dirfd, const char *path, struct stat64 *sb, int flags) {
    char buf[SHIM_MAX_PATH];
    const char *p = rewrite(path, buf, sizeof(buf));
    if (p) { record(path, p); path = p; }
    fstatat64_fn real = (fstatat64_fn)sym("fstatat64");
    if (!real) real = (fstatat64_fn)sym("fstatat");
    if (!real) { errno = ENOSYS; return -1; }
    return real(dirfd, path, sb, flags);
}

/* ---------- access 系列 ---------- */
int access(const char *path, int mode) {
    char buf[SHIM_MAX_PATH];
    const char *p = rewrite(path, buf, sizeof(buf));
    if (p) { record(path, p); path = p; }
    access_fn real = (access_fn)sym("access");
    if (!real) { errno = ENOSYS; return -1; }
    return real(path, mode);
}

int faccessat(int dirfd, const char *path, int mode, int flags) {
    char buf[SHIM_MAX_PATH];
    const char *p = rewrite(path, buf, sizeof(buf));
    if (p) { record(path, p); path = p; }
    faccessat_fn real = (faccessat_fn)sym("faccessat");
    if (!real) { errno = ENOSYS; return -1; }
    return real(dirfd, path, mode, flags);
}

/* ---------- stdio ---------- */
FILE *fopen(const char *path, const char *mode) {
    char buf[SHIM_MAX_PATH];
    const char *p = rewrite(path, buf, sizeof(buf));
    if (p) { record(path, p); path = p; }
    fopen_fn real = (fopen_fn)sym("fopen");
    if (!real) { errno = ENOSYS; return NULL; }
    return real(path, mode);
}

FILE *freopen(const char *path, const char *mode, FILE *stream) {
    char buf[SHIM_MAX_PATH];
    const char *p = rewrite(path, buf, sizeof(buf));
    if (p) { record(path, p); path = p; }
    freopen_fn real = (freopen_fn)sym("freopen");
    if (!real) { errno = ENOSYS; return NULL; }
    return real(path, mode, stream);
}

/* ---------- realpath ---------- */
char *realpath(const char *path, char *resolved) {
    char buf[SHIM_MAX_PATH];
    const char *p = rewrite(path, buf, sizeof(buf));
    if (p) { record(path, p); path = p; }
    realpath_fn real = (realpath_fn)sym("realpath");
    if (!real) { errno = ENOSYS; return NULL; }
    char *ret = real(path, resolved);
    /*
     * 真 realpath 返回的是宿主绝对路径；把它反向映射回客体视角，
     * 这样调用者看到的仍是 /system/... 而不是 /data/user/0/...
     */
    if (ret) {
        char guest[SHIM_MAX_PATH];
        if (vm_paths_unmap(ret, guest, sizeof(guest)) == 0) {
            snprintf(ret, strlen(ret) + 1, "%s", guest);
        }
    }
    return ret;
}

/* ---------- 文件系统修改操作 ---------- */
int renameat(int olddirfd, const char *oldpath,
             int newdirfd, const char *newpath) {
    char obuf[SHIM_MAX_PATH], nbuf[SHIM_MAX_PATH];
    const char *o = rewrite(oldpath, obuf, sizeof(obuf));
    const char *n = rewrite(newpath, nbuf, sizeof(nbuf));
    if (o) { record(oldpath, o); oldpath = o; }
    if (n) record(newpath, n), newpath = n;
    renameat_fn real = (renameat_fn)sym("renameat");
    if (!real) { errno = ENOSYS; return -1; }
    return real(olddirfd, oldpath, newdirfd, newpath);
}

int unlinkat(int dirfd, const char *path, int flags) {
    char buf[SHIM_MAX_PATH];
    const char *p = rewrite(path, buf, sizeof(buf));
    if (p) { record(path, p); path = p; }
    unlinkat_fn real = (unlinkat_fn)sym("unlinkat");
    if (!real) { errno = ENOSYS; return -1; }
    return real(dirfd, path, flags);
}

int mkdirat(int dirfd, const char *path, mode_t mode) {
    char buf[SHIM_MAX_PATH];
    const char *p = rewrite(path, buf, sizeof(buf));
    if (p) { record(path, p); path = p; }
    mkdirat_fn real = (mkdirat_fn)sym("mkdirat");
    if (!real) { errno = ENOSYS; return -1; }
    return real(dirfd, path, mode);
}
