/*
 * 绕过 App 数据目录的 noexec 挂载：
 * 把客体 ELF 读进 memfd（匿名内存文件），再 execve("/proc/self/fd/N")。
 * 匿名映射不受 noexec 限制。对象：linker64 / dalvikvm64 等。
 */
#include "vm_memfd.h"

#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/syscall.h>
#include <sys/stat.h>

/* bionic 未暴露 memfd_create wrapper，直接 syscall。
 * arm64/asm-generic 号为 279。 */
#ifndef SYS_memfd_create
#define SYS_memfd_create 279
#endif
extern long syscall(long number, ...);

int vm_memfd_load(const char *path, char *fdpath_out, size_t fdpath_len) {
    if (!path) return -1;

    /* 打开源文件 */
    int src = open(path, O_RDONLY | O_CLOEXEC);
    if (src < 0) return -1;

    /* 创建 memfd（不带 CLOEXEC，execve 时能保留 fd） */
    int fd = (int)syscall(SYS_memfd_create, "keal_vm_exec", 0u);
    if (fd < 0) { close(src); return -2; }

    /* 拷贝内容 */
    char buf[16384];
    ssize_t n;
    while ((n = read(src, buf, sizeof(buf))) > 0) {
        ssize_t w = 0;
        while (w < n) {
            ssize_t k = write(fd, buf + w, (size_t)(n - w));
            if (k <= 0) { close(src); close(fd); return -3; }
            w += k;
        }
    }
    close(src);
    if (n < 0) { close(fd); return -3; }

    /* 确保内容可见后再执行 */
    fsync(fd);

    snprintf(fdpath_out, fdpath_len, "/proc/self/fd/%d", fd);
    return fd;
}
