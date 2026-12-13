#ifndef KEAL_VM_GUEST_ASHMEM_COMPAT_H
#define KEAL_VM_GUEST_ASHMEM_COMPAT_H
#include <stddef.h>
#include <stdint.h>

/* Returns -2 when the per-run backend is not configured, otherwise an FD or -1. */
int guest_ashmem_open(int flags);
int guest_ashmem_create_region(const char *name, size_t size);
int guest_ashmem_is_fd(int fd);
/* handled is set when request belongs to the file-backed ashmem subset. */
int guest_ashmem_ioctl(int fd, unsigned long request, uintptr_t arg, int *handled);
/* Filters the protection requested for a region FD; returns -1 on policy/error. */
int guest_ashmem_filter_fd_prot(int fd, int *protection);
/* If an mprotect range overlaps a pool mapping, removes PROT_EXEC. */
int guest_ashmem_filter_range_prot(void *address, size_t size, int *protection);
int guest_ashmem_is_valid(int fd);
#endif
