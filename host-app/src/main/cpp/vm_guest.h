// Keal-VM - guest init prototype
// 宿主 App 承担 init：按清单拉起客体进程，客体侧只看到自己的 /system /data。
#ifndef KEAL_VM_VM_GUEST_H
#define KEAL_VM_VM_GUEST_H

typedef struct {
    const char *rootfs;      // 客体根文件系统（宿主绝对路径）
    const char *state_root;  // 属性/状态目录
    const char *prop_file;   // 私有属性区初始值
    void (*on_log)(const char *line);  // 日志回调（可为空）
} vm_guest_cfg_t;

// 返回 0 表示客体已就绪（写 ready 标记并拉起服务进程）
int vm_guest_boot(const vm_guest_cfg_t *cfg);

// 停止所有客体进程
void vm_guest_shutdown(void);

// 当前客体进程数
int vm_guest_proc_count(void);

#endif
