// Keal-VM - minimal guest<->host transport
#include "vm_binder.h"

#include <sys/socket.h>
#include <sys/un.h>
#include <sys/select.h>
#include <unistd.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>

static int make_addr(struct sockaddr_un *a, const char *state_root) {
    memset(a, 0, sizeof(*a));
    a->sun_family = AF_UNIX;
    snprintf(a->sun_path, sizeof(a->sun_path), "%s/%s", state_root, VM_BINDER_NAME);
    return 0;
}

int vm_binder_host_init(const char *state_root) {
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    struct sockaddr_un a;
    make_addr(&a, state_root);
    unlink(a.sun_path);
    if (bind(fd, (struct sockaddr *)&a, sizeof(a)) != 0) { close(fd); return -1; }
    if (listen(fd, 8) != 0) { close(fd); return -1; }
    return fd;
}

int vm_binder_host_accept(int listen_fd, int timeout_ms) {
    fd_set rf;
    FD_ZERO(&rf);
    FD_SET(listen_fd, &rf);
    struct timeval tv = { timeout_ms / 1000, (timeout_ms % 1000) * 1000 };
    int r = select(listen_fd + 1, &rf, NULL, NULL, &tv);
    if (r <= 0) return -1;
    return accept4(listen_fd, NULL, NULL, SOCK_CLOEXEC);
}

int vm_binder_send(int fd, const void *buf, int len) {
    uint32_t n = (uint32_t)len;
    if (write(fd, &n, 4) != 4) return -1;
    int off = 0;
    while (off < len) {
        ssize_t w = write(fd, (const char *)buf + off, len - off);
        if (w <= 0) return -1;
        off += (int)w;
    }
    return len;
}

int vm_binder_recv(int fd, void *buf, int cap) {
    uint32_t n = 0;
    if (read(fd, &n, 4) != 4) return -1;
    if ((int)n > cap) n = cap;
    int off = 0;
    while (off < (int)n) {
        ssize_t r = read(fd, (char *)buf + off, n - off);
        if (r <= 0) return -1;
        off += (int)r;
    }
    return (int)n;
}

int vm_binder_guest_connect(const char *state_root) {
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    struct sockaddr_un a;
    make_addr(&a, state_root);
    if (connect(fd, (struct sockaddr *)&a, sizeof(a)) != 0) { close(fd); return -1; }
    return fd;
}

void vm_binder_close(int fd) { if (fd >= 0) close(fd); }
