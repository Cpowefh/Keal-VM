#define _GNU_SOURCE 1
#include "guest_ashmem_compat.h"
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/ashmem.h>
#include <limits.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#ifndef O_TMPFILE
#define O_TMPFILE 020000000
#endif
#ifndef SYS_flock
#define SYS_flock 32
#endif
#ifndef SYS_pread64
#define SYS_pread64 __NR_pread64
#endif
#ifndef SYS_pwrite64
#define SYS_pwrite64 __NR_pwrite64
#endif

#define VM_ASHMEM_MAGIC 0x564d4153u
#define VM_ASHMEM_VERSION 1u
#define VM_ASHMEM_FILE_PREFIX "ashmem-"
#define VM_ASHMEM_FILE_SUFFIX ".region"

struct vm_ashmem_meta {
    uint32_t magic;
    uint32_t version;
    uint32_t size_set;
    uint32_t prot_mask;
    char name[ASHMEM_NAME_LEN];
};
_Static_assert(sizeof(struct vm_ashmem_meta) < 512, "ashmem sidecar metadata size");

static _Atomic uint32_t next_region;
static _Atomic int backend_logged;
static _Atomic int exec_downgrade_logs;
static _Atomic int pool_mapping_seen;

static int path_prefix(const char *path, const char *prefix) {
    size_t n = prefix ? strlen(prefix) : 0;
    return n && !strncmp(path, prefix, n) && (path[n] == '/' || path[n] == '\0');
}

static int pool_path(char out[PATH_MAX]) {
    const char *logs = getenv("KEAL_VM_BOOT_LOG_DIR");
    if (!logs || logs[0] != '/' || strstr(logs, "/../") ||
        (strlen(logs) >= 3 && !strcmp(logs + strlen(logs) - 3, "/.."))) {
        errno = ENOENT;
        return -1;
    }
    if (snprintf(out, PATH_MAX, "%s/ashmem_pool", logs) >= PATH_MAX) {
        errno = ENAMETOOLONG;
        return -1;
    }
    return 0;
}

static int open_pool_dir(void) {
    char path[PATH_MAX];
    if (pool_path(path)) return -1;
    if (syscall(SYS_mkdirat, AT_FDCWD, path, 0700) && errno != EEXIST) return -1;
    int fd = (int)syscall(SYS_openat, AT_FDCWD, path,
                          O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW, 0);
    if (fd < 0) return -1;
    struct stat st;
    int stat_result = (int)syscall(SYS_fstat, fd, &st);
    if (stat_result || !S_ISDIR(st.st_mode) ||
        st.st_uid != (uid_t)syscall(SYS_getuid) || (st.st_mode & 0077)) {
        int saved = stat_result ? errno : EACCES;
        syscall(SYS_close, fd);
        errno = saved;
        return -1;
    }
    return fd;
}

static int fd_region_path(int fd, char out[PATH_MAX]) {
    char proc[64], pool[PATH_MAX];
    if (fd < 0 || pool_path(pool)) return 0;
    int n = snprintf(proc, sizeof(proc), "/proc/self/fd/%d", fd);
    if (n <= 0 || n >= (int)sizeof(proc)) return 0;
    ssize_t got = syscall(SYS_readlinkat, AT_FDCWD, proc, out, PATH_MAX - 1);
    if (got <= 0 || got >= PATH_MAX - 1) return 0;
    out[got] = '\0';
    if (!path_prefix(out, pool) || strstr(out, " (deleted)")) return 0;
    const char *base = strrchr(out, '/');
    base = base ? base + 1 : out;
    size_t len = strlen(base), prefix = strlen(VM_ASHMEM_FILE_PREFIX), suffix = strlen(VM_ASHMEM_FILE_SUFFIX);
    if (len <= prefix + suffix || strncmp(base, VM_ASHMEM_FILE_PREFIX, prefix) ||
        strcmp(base + len - suffix, VM_ASHMEM_FILE_SUFFIX)) return 0;
    struct stat st;
    if (syscall(SYS_fstat, fd, &st) || !S_ISREG(st.st_mode) ||
        st.st_uid != (uid_t)syscall(SYS_getuid)) return 0;
    return 1;
}

int guest_ashmem_is_fd(int fd) {
    char path[PATH_MAX];
    return fd_region_path(fd, path);
}

static int open_meta_for_region_path(const char *region, int writable) {
    char meta[PATH_MAX];
    if (snprintf(meta, sizeof(meta), "%s.meta", region) >= (int)sizeof(meta)) {
        errno = ENAMETOOLONG;
        return -1;
    }
    int flags = (writable ? O_RDWR : O_RDONLY) | O_CLOEXEC | O_NOFOLLOW;
    int fd = (int)syscall(SYS_openat, AT_FDCWD, meta, flags, 0);
    if (fd < 0) return -1;
    struct stat st;
    if (syscall(SYS_fstat, fd, &st) || !S_ISREG(st.st_mode) ||
        st.st_uid != (uid_t)syscall(SYS_getuid) || st.st_size != (off_t)sizeof(struct vm_ashmem_meta)) {
        int saved = errno ? errno : EPROTO;
        syscall(SYS_close, fd);
        errno = saved;
        return -1;
    }
    return fd;
}

static int lock_meta(int fd, struct vm_ashmem_meta *meta, int writeback) {
    if (syscall(SYS_flock, fd, LOCK_EX)) return -1;
    ssize_t n = syscall(SYS_pread64, fd, meta, sizeof(*meta), 0);
    if (n != (ssize_t)sizeof(*meta) || meta->magic != VM_ASHMEM_MAGIC ||
        meta->version != VM_ASHMEM_VERSION ||
        (meta->prot_mask & ~(PROT_READ | PROT_WRITE | PROT_EXEC))) {
        int saved = n < 0 ? errno : EPROTO;
        syscall(SYS_flock, fd, LOCK_UN);
        errno = saved;
        return -1;
    }
    (void)writeback;
    return 0;
}

static int store_meta_unlock(int fd, const struct vm_ashmem_meta *meta) {
    ssize_t n = syscall(SYS_pwrite64, fd, meta, sizeof(*meta), 0);
    int saved = n == (ssize_t)sizeof(*meta) ? 0 : (n < 0 ? errno : EIO);
    syscall(SYS_flock, fd, LOCK_UN);
    if (saved) { errno = saved; return -1; }
    return 0;
}

static int load_meta_unlock(int fd) {
    syscall(SYS_flock, fd, LOCK_UN);
    return 0;
}

static int new_region_fd(void) {
    int dir = open_pool_dir();
    if (dir < 0) return -1;
    int fd = -1, meta_fd = -1;
    char name[96], meta_name[112] = {0};
    for (int attempt = 0; attempt < 64; ++attempt) {
        struct timespec ts;
        if (clock_gettime(CLOCK_MONOTONIC, &ts)) { ts.tv_sec = 0; ts.tv_nsec = 0; }
        uint32_t seq = atomic_fetch_add(&next_region, 1);
        int n = snprintf(name, sizeof(name), VM_ASHMEM_FILE_PREFIX "%08x-%08x-%08x" VM_ASHMEM_FILE_SUFFIX,
                         (unsigned)syscall(SYS_getpid), (unsigned)ts.tv_nsec, seq);
        if (n <= 0 || n >= (int)sizeof(name)) { errno = ENAMETOOLONG; break; }
        fd = (int)syscall(SYS_openat, dir, name,
                          O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (fd >= 0) break;
        if (errno != EEXIST) break;
    }
    if (fd < 0) { int saved = errno; syscall(SYS_close, dir); errno = saved; return -1; }
    if (snprintf(meta_name, sizeof(meta_name), "%s.meta", name) >= (int)sizeof(meta_name)) {
        errno = ENAMETOOLONG; goto fail;
    }
    meta_fd = (int)syscall(SYS_openat, dir, meta_name,
                           O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (meta_fd < 0) goto fail;
    struct vm_ashmem_meta meta;
    memset(&meta, 0, sizeof(meta));
    meta.magic = VM_ASHMEM_MAGIC;
    meta.version = VM_ASHMEM_VERSION;
    meta.prot_mask = PROT_READ | PROT_WRITE; /* This backend never grants execute permission. */
    if (syscall(SYS_ftruncate, meta_fd, (off_t)sizeof(meta)) ||
        syscall(SYS_pwrite64, meta_fd, &meta, sizeof(meta), 0) != (ssize_t)sizeof(meta)) goto fail;
    syscall(SYS_close, meta_fd);
    syscall(SYS_close, dir);
    if (!atomic_exchange(&backend_logged, 1)) {
        char line[PATH_MAX + 128];
        char pool[PATH_MAX];
        if (!pool_path(pool)) {
            int len = snprintf(line, sizeof(line), "GUEST_ASHMEM_FILE_BACKEND_ACTIVE pool=%s kernel_ashmem=no exec_kernel_enforcement=no\n", pool);
            if (len > 0 && len < (int)sizeof(line)) syscall(SYS_write, STDERR_FILENO, line, (size_t)len);
        }
    }
    return fd;
fail:
    {
        int saved = errno ? errno : EIO;
        if (meta_fd >= 0) syscall(SYS_close, meta_fd);
        syscall(SYS_unlinkat, dir, name, 0);
        if (meta_name[0]) syscall(SYS_unlinkat, dir, meta_name, 0);
        syscall(SYS_close, fd);
        syscall(SYS_close, dir);
        errno = saved;
        return -1;
    }
}

int guest_ashmem_open(int flags) {
    if (!getenv("KEAL_VM_BOOT_LOG_DIR")) return -2;
    if ((flags & O_ACCMODE) != O_RDWR || (flags & (O_CREAT | O_TRUNC | O_DIRECTORY)) ||
        ((flags & O_TMPFILE) == O_TMPFILE)) {
        errno = EINVAL;
        return -1;
    }
    return new_region_fd();
}

static int set_region_name(int fd, const char *name) {
    char region[PATH_MAX];
    if (!fd_region_path(fd, region)) { errno = EBADF; return -1; }
    int meta_fd = open_meta_for_region_path(region, 1);
    if (meta_fd < 0) return -1;
    struct vm_ashmem_meta meta;
    if (lock_meta(meta_fd, &meta, 1)) { int saved = errno; syscall(SYS_close, meta_fd); errno = saved; return -1; }
    memset(meta.name, 0, sizeof(meta.name));
    if (name) {
        size_t n = strnlen(name, sizeof(meta.name) - 1);
        memcpy(meta.name, name, n);
    }
    int result = store_meta_unlock(meta_fd, &meta);
    int saved = errno;
    syscall(SYS_close, meta_fd);
    errno = saved;
    return result;
}

static int set_region_size(int fd, size_t size) {
    char region[PATH_MAX];
    if (!fd_region_path(fd, region)) { errno = EBADF; return -1; }
    if (!size || size > (size_t)INT64_MAX) { errno = EINVAL; return -1; }
    int meta_fd = open_meta_for_region_path(region, 1);
    if (meta_fd < 0) return -1;
    struct vm_ashmem_meta meta;
    if (lock_meta(meta_fd, &meta, 1)) { int saved = errno; syscall(SYS_close, meta_fd); errno = saved; return -1; }
    if (meta.size_set) {
        syscall(SYS_flock, meta_fd, LOCK_UN);
        syscall(SYS_close, meta_fd);
        errno = EINVAL;
        return -1;
    }
    if (syscall(SYS_ftruncate, fd, (off_t)size)) {
        int saved = errno; syscall(SYS_flock, meta_fd, LOCK_UN); syscall(SYS_close, meta_fd); errno = saved; return -1;
    }
    meta.size_set = 1;
    int result = store_meta_unlock(meta_fd, &meta);
    int saved = errno;
    syscall(SYS_close, meta_fd);
    errno = saved;
    return result;
}

int guest_ashmem_create_region(const char *name, size_t size) {
    int fd = guest_ashmem_open(O_RDWR | O_CLOEXEC);
    if (fd == -2) {
        int (*next)(const char *, size_t) = (int (*)(const char *, size_t))dlsym(RTLD_NEXT, "ashmem_create_region");
        if (!next) { errno = ENOSYS; return -1; }
        return next(name, size);
    }
    if (fd < 0) return -1;
    if (set_region_name(fd, name) || set_region_size(fd, size)) {
        int saved = errno;
        char path[PATH_MAX];
        if (fd_region_path(fd, path)) {
            char meta[PATH_MAX];
            snprintf(meta, sizeof(meta), "%s.meta", path);
            syscall(SYS_unlinkat, AT_FDCWD, meta, 0);
            syscall(SYS_unlinkat, AT_FDCWD, path, 0);
        }
        syscall(SYS_close, fd);
        errno = saved;
        return -1;
    }
    return fd;
}

int ashmem_create_region(const char *name, size_t size) {
    return guest_ashmem_create_region(name, size);
}

int ashmem_get_size_region(int fd){
 if(guest_ashmem_is_fd(fd)){int handled=0;return guest_ashmem_ioctl(fd,ASHMEM_GET_SIZE,0,&handled);}
 int (*next)(int)=(int (*)(int))dlsym(RTLD_NEXT,"ashmem_get_size_region");
 if(!next){errno=ENOSYS;return -1;}
 return next(fd);
}
int ashmem_set_prot_region(int fd,int protection){
 if(guest_ashmem_is_fd(fd)){int handled=0;return guest_ashmem_ioctl(fd,ASHMEM_SET_PROT_MASK,(uintptr_t)protection,&handled);}
 int (*next)(int,int)=(int (*)(int,int))dlsym(RTLD_NEXT,"ashmem_set_prot_region");
 if(!next){errno=ENOSYS;return -1;}
 return next(fd,protection);
}
int ashmem_valid(int fd) {
    if (guest_ashmem_is_fd(fd)) return 1;
    int (*next)(int) = (int (*)(int))dlsym(RTLD_NEXT, "ashmem_valid");
    return next ? next(fd) : 0;
}

int guest_ashmem_ioctl(int fd, unsigned long request, uintptr_t arg, int *handled) {
    *handled = 0;
    char region[PATH_MAX];
    if (!fd_region_path(fd, region)) return -1;
    *handled = 1;
    int meta_fd;
    struct vm_ashmem_meta meta;
    struct stat st;
    switch (request) {
        case ASHMEM_GET_SIZE:
            if (syscall(SYS_fstat, fd, &st)) return -1;
            if (st.st_size > INT_MAX) { errno = EOVERFLOW; return -1; }
            return (int)st.st_size;
        case ASHMEM_SET_NAME:
            if (!arg) { errno = EFAULT; return -1; }
            return set_region_name(fd, (const char *)arg);
        case ASHMEM_GET_NAME:
            if (!arg) { errno = EFAULT; return -1; }
            meta_fd = open_meta_for_region_path(region, 0);
            if (meta_fd < 0) return -1;
            if (lock_meta(meta_fd, &meta, 0)) { int saved=errno; syscall(SYS_close,meta_fd); errno=saved; return -1; }
            memcpy((void *)arg, meta.name, sizeof(meta.name));
            load_meta_unlock(meta_fd);
            syscall(SYS_close, meta_fd);
            return 0;
        case ASHMEM_SET_SIZE:
            return set_region_size(fd, (size_t)arg);
        case ASHMEM_SET_PROT_MASK:
            meta_fd = open_meta_for_region_path(region, 1);
            if (meta_fd < 0) return -1;
            if (lock_meta(meta_fd, &meta, 1)) { int saved=errno; syscall(SYS_close,meta_fd); errno=saved; return -1; }
            if ((arg & ~(uintptr_t)(PROT_READ | PROT_WRITE | PROT_EXEC)) || (arg & PROT_EXEC)) {
                syscall(SYS_flock, meta_fd, LOCK_UN); syscall(SYS_close, meta_fd); errno = EACCES; return -1;
            }
            if (((uint32_t)arg & meta.prot_mask) != (uint32_t)arg) {
                syscall(SYS_flock, meta_fd, LOCK_UN); syscall(SYS_close, meta_fd); errno = EINVAL; return -1;
            }
            meta.prot_mask = (uint32_t)arg;
            {
                int result = store_meta_unlock(meta_fd, &meta); int saved=errno;
                syscall(SYS_close, meta_fd); errno=saved; return result;
            }
        case ASHMEM_GET_PROT_MASK:
            meta_fd = open_meta_for_region_path(region, 0);
            if (meta_fd < 0) return -1;
            if (lock_meta(meta_fd, &meta, 0)) { int saved=errno; syscall(SYS_close,meta_fd); errno=saved; return -1; }
            load_meta_unlock(meta_fd);
            syscall(SYS_close, meta_fd);
            return (int)meta.prot_mask;
        case ASHMEM_GET_FILE_ID:
            if (!arg) { errno = EFAULT; return -1; }
            if (syscall(SYS_fstat, fd, &st)) return -1;
            *(unsigned long *)arg = (unsigned long)st.st_ino;
            return 0;
        case ASHMEM_PIN:
        case ASHMEM_UNPIN:
        case ASHMEM_GET_PIN_STATUS:
        case ASHMEM_PURGE_ALL_CACHES:
            errno = ENOTSUP;
            return -1;
        default:
            *handled = 0;
            return -1;
    }
}

int guest_ashmem_filter_fd_prot(int fd, int *protection) {
    char region[PATH_MAX];
    if (!fd_region_path(fd, region)) return 0;
    int meta_fd = open_meta_for_region_path(region, 0);
    if (meta_fd < 0) return -1;
    struct vm_ashmem_meta meta;
    if (lock_meta(meta_fd, &meta, 0)) { int saved=errno; syscall(SYS_close,meta_fd); errno=saved; return -1; }
    load_meta_unlock(meta_fd);
    syscall(SYS_close, meta_fd);
    if (*protection & PROT_EXEC) {
        *protection &= ~PROT_EXEC;
        int count = atomic_fetch_add(&exec_downgrade_logs, 1);
        if (count < 16) {
            char line[192];
            int n = snprintf(line, sizeof(line), "GUEST_ASHMEM_EXEC_DOWNGRADED api=mmap pid=%u fd=%d requested_exec=1\n",
                             (unsigned)syscall(SYS_getpid), fd);
            if (n > 0 && n < (int)sizeof(line)) syscall(SYS_write, STDERR_FILENO, line, (size_t)n);
        }
    }
    int access = *protection & (PROT_READ | PROT_WRITE | PROT_EXEC);
    if (access & ~(int)meta.prot_mask) { errno = EACCES; return -1; }
    atomic_store(&pool_mapping_seen,1);
    return 1;
}

static int mapping_path_is_region(const char *path) {
    char pool[PATH_MAX];
    if (pool_path(pool) || !path_prefix(path, pool)) return 0;
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    size_t n = strlen(base), p = strlen(VM_ASHMEM_FILE_PREFIX), s = strlen(VM_ASHMEM_FILE_SUFFIX);
    return n > p + s && !strncmp(base, VM_ASHMEM_FILE_PREFIX, p) &&
           !strcmp(base + n - s, VM_ASHMEM_FILE_SUFFIX);
}

static int parse_map_line(char *line, uintptr_t *start, uintptr_t *end, char **path) {
    char *p = line, *q = NULL;
    errno = 0;
    unsigned long long a = strtoull(p, &q, 16);
    if (errno || !q || *q != '-') return 0;
    unsigned long long b = strtoull(q + 1, &p, 16);
    if (errno || p == q + 1) return 0;
    while (*p == ' ') ++p;
    if (strlen(p) < 4) return 0;
    p += 4;
    for (int field = 0; field < 3; ++field) {
        while (*p == ' ') ++p;
        while (*p && *p != ' ') ++p;
    }
    while (*p == ' ') ++p;
    *start = (uintptr_t)a;
    *end = (uintptr_t)b;
    *path = p;
    char *nl = strchr(p, '\n');
    if (nl) *nl = '\0';
    return 1;
}

static int region_prot_mask_by_path(const char *region, uint32_t *mask) {
    int meta_fd = open_meta_for_region_path(region, 0);
    if (meta_fd < 0) return -1;
    struct vm_ashmem_meta meta;
    if (lock_meta(meta_fd, &meta, 0)) { int saved=errno; syscall(SYS_close,meta_fd); errno=saved; return -1; }
    load_meta_unlock(meta_fd);
    syscall(SYS_close, meta_fd);
    *mask = meta.prot_mask;
    return 0;
}

int guest_ashmem_filter_range_prot(void *address, size_t size, int *protection) {
    if (!size || !(*protection & (PROT_READ | PROT_WRITE | PROT_EXEC)) || !atomic_load(&pool_mapping_seen)) return 0;
    uintptr_t begin = (uintptr_t)address;
    if (size > UINTPTR_MAX - begin) return 0;
    uintptr_t finish = begin + size;
    int fd = (int)syscall(SYS_openat, AT_FDCWD, "/proc/self/maps", O_RDONLY | O_CLOEXEC, 0);
    if (fd < 0) return 0;
    char data[16384];
    size_t used = 0;
    int found = 0, skipping = 0;
    for (;;) {
        ssize_t n = syscall(SYS_read, fd, data + used, sizeof(data) - used - 1);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        used += (size_t)n;
        data[used] = '\0';
        char *line = data, *nl;
        while ((nl = memchr(line, '\n', used - (size_t)(line - data))) != NULL) {
            if (skipping) { skipping = 0; line = nl + 1; continue; }
            *nl = '\0';
            uintptr_t lo, hi;
            char *path;
            if (parse_map_line(line, &lo, &hi, &path) && lo < finish && hi > begin && mapping_path_is_region(path)) {
                uint32_t mask;
                if (region_prot_mask_by_path(path, &mask)) {
                    int saved=errno; syscall(SYS_close,fd); errno=saved; return -1;
                }
                found = 1;
                if (*protection & PROT_EXEC) {
                    *protection &= ~PROT_EXEC;
                    int count = atomic_fetch_add(&exec_downgrade_logs, 1);
                    if (count < 16) {
                        char notice[192];
                        int k = snprintf(notice, sizeof(notice), "GUEST_ASHMEM_EXEC_DOWNGRADED api=mprotect pid=%u requested_exec=1\n",
                                         (unsigned)syscall(SYS_getpid));
                        if (k > 0 && k < (int)sizeof(notice)) syscall(SYS_write, STDERR_FILENO, notice, (size_t)k);
                    }
                }
                int access = *protection & (PROT_READ | PROT_WRITE | PROT_EXEC);
                if (access & ~(int)mask) {
                    syscall(SYS_close,fd); errno=EACCES; return -1;
                }
            }
            line = nl + 1;
        }
        size_t consumed = (size_t)(line - data);
        if (consumed) { memmove(data, data + consumed, used - consumed); used -= consumed; }
        if (used == sizeof(data) - 1) {
            used = 0;
            skipping = 1;
        }
    }
    syscall(SYS_close, fd);
    return found;
}
