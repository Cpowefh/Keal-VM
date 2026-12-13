// Keal-VM - guest path redirection layer (prototype)
// 客体绝对路径 -> App 私有目录映射。全部自研。
#ifndef KEAL_VM_VM_PATHS_H
#define KEAL_VM_VM_PATHS_H

#include <stddef.h>

#define VM_MAX_ROOT 512
#define VM_MAX_PATH 2048

// 初始化映射根：guest 的 "/" 对应 host_root 目录
// 对应环境变量 VM_ROOTFS / VM_HOST_ROOT / VM_STATE_ROOT
int vm_paths_init(const char *rootfs, const char *host_root, const char *state_root);

// 把客体路径重写为宿主真实路径。返回 0 成功。
// guest "/system/bin/sh" -> "<rootfs>/system/bin/sh"
int vm_paths_map(const char *guest_path, char *out, size_t out_len);

// 若 path 已是宿主绝对路径且位于 rootfs 之下，反向映射回客体路径。
int vm_paths_unmap(const char *host_path, char *out, size_t out_len);

// 便捷判断：该客体路径是否落在需要重定向的绝对路径集合内
int vm_paths_should_redirect(const char *guest_path);

const char *vm_paths_rootfs(void);

/** 标记当前进程为客体进程（fork 后由子进程调用）。
 * 未标记时 shim 完全透传，避免影响宿主 App 自身。 */
void vm_paths_mark_guest_process(void);
void vm_paths_unmark_guest_process(void);
int vm_paths_is_guest_process(void);

#endif
