#ifndef KEAL_VM_DISPLAY_PROTOCOL_H
#define KEAL_VM_DISPLAY_PROTOCOL_H
#include <stdint.h>
#define VM_DISPLAY_MAGIC 0x564d4631u
#define VM_DISPLAY_MAX_BYTES (64u*1024u*1024u)
#define VM_DISPLAY_TOKEN_BYTES 32u
/* Explicit CPU copy transport for pinned Redroid RGBA8888 client targets.
 * Not an HWC native-handle wire, DMA-BUF protocol or hardware acceleration.
 * One SOCK_SEQPACKET message + exactly one SCM_RIGHTS regular-file descriptor.
 * Sender retains buffer and waits for real copy acknowledgement before reuse. */
struct vm_display_frame {
 uint32_t magic,version,width,height,stride,format;
 uint64_t sequence,offset,bytes;
 char token[VM_DISPLAY_TOKEN_BYTES];
};
_Static_assert(sizeof(struct vm_display_frame)==80,"display wire ABI");
/* Shared checked implementation, linked into host/guest native libraries. */
extern int keal_vm_display_dimensions(const struct vm_display_frame *frame);
static inline int vm_display_dimensions(const struct vm_display_frame *f){
 return keal_vm_display_dimensions(f);
}
#endif
