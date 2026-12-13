// Keal-VM - 阶段 3：客体 ELF 执行器
// 用客体自己的 linker64 加载并执行客体 ELF，路径由 guest shim 重定向。
#ifndef KEAL_VM_VM_ELF_H
#define KEAL_VM_VM_ELF_H

#include <sys/types.h>

typedef struct {
    const char *guest_exec;    // 客体视角路径，如 /system/bin/servicemanager
    const char *linker_path;   // linker64 的宿主绝对路径
    const char *elf_path;      // 客体 ELF 的宿主绝对路径
    void (*on_log)(const char *);
} vm_elf_cfg_t;

/**
 * 用 linker64 <elf_path> 方式执行客体 ELF。
 * 返回子进程 pid，失败返回 -1。
 * 环境变量由调用方设置（VM_ROOTFS / LD_LIBRARY_PATH / LD_PRELOAD 等）。
 */
int vm_elf_exec(const vm_elf_cfg_t *cfg, pid_t *out_pid);

/** 检查 ELF 是否有效（magic + class + machine） */
int vm_elf_check(const char *host_path, char *desc, int desc_len);

#endif
