// Keal-VM - minimal guest<->host transport (prototype of a binder bridge)
// Unix domain socket + 长度前缀帧，宿主侧做端点代理。
#ifndef KEAL_VM_VM_BINDER_H
#define KEAL_VM_VM_BINDER_H

#define VM_BINDER_NAME "keal_vm.sock"

int vm_binder_host_init(const char *state_root);   // 宿主侧：建 socket 并 listen
int vm_binder_host_accept(int listen_fd, int timeout_ms);
int vm_binder_send(int fd, const void *buf, int len);
int vm_binder_recv(int fd, void *buf, int cap);
void vm_binder_close(int fd);

// 客体侧：连宿主端点
int vm_binder_guest_connect(const char *state_root);

#endif
