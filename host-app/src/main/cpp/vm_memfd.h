#ifndef KEAL_VM_VM_MEMFD_H
#define KEAL_VM_VM_MEMFD_H

#include <stddef.h>

/**
 * 把 path 指向的 ELF 读入 memfd，返回 fd，并把 "/proc/self/fd/<fd>" 写入 fdpath_out。
 * 调用方用 execve(fdpath_out, ...) 即可绕过 noexec 数据目录。
 * 返回 fd (>=0) 成功；-1 open 失败；-2 memfd_create 失败；-3 写入失败。
 */
int vm_memfd_load(const char *path, char *fdpath_out, size_t fdpath_len);

#endif
