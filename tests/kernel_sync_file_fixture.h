#ifndef KEAL_VM_KERNEL_SYNC_FILE_FIXTURE_H
#define KEAL_VM_KERNEL_SYNC_FILE_FIXTURE_H
/* Development-only real kernel fence producer. Never built into the APK.
 * Minimal KGSL syncsource UAPI, verified against:
 * https://android.googlesource.com/kernel/msm/+/25423157b70a8f2250860e72e63b29e28872220c/include/uapi/linux/msm_kgsl.h
 * Only creates/signals/destroys this process's syncsource. No GPU submission,
 * graphics memory, power controls, host Binder, privileges or fake fence FDs.
 * A denied/missing ioctl is a real test failure, never a simulated fallback. */
#include <assert.h>
#include <fcntl.h>
#include <linux/sync_file.h>
#include <poll.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <unistd.h>
struct vm_kgsl_source {uint32_t id,pad[3];};
struct vm_kgsl_fence {uint32_t id;int32_t fd;uint32_t pad[4];};
#define VM_KGSL_SOURCE_CREATE _IOWR(0x09,0x40,struct vm_kgsl_source)
#define VM_KGSL_SOURCE_DESTROY _IOWR(0x09,0x41,struct vm_kgsl_source)
#define VM_KGSL_FENCE_CREATE _IOWR(0x09,0x42,struct vm_kgsl_fence)
#define VM_KGSL_FENCE_SIGNAL _IOWR(0x09,0x43,struct vm_kgsl_fence)
_Static_assert(sizeof(struct vm_kgsl_source)==16,"documented syncsource UAPI");
_Static_assert(sizeof(struct vm_kgsl_fence)==24,"documented syncsource fence UAPI");
struct kernel_fence_source {int device;uint32_t id;};
static struct kernel_fence_source kernel_fence_source_open(void){
 /* Guest tests inherit this explicitly from the unpreloaded harness; no guest
  * filesystem rule is loosened to expose a host GPU device. */
 const char *inherited=getenv("KEAL_VM_TEST_SYNC_DEVICE_FD");int device;
 if(inherited){char *end=NULL;long number=strtol(inherited,&end,10);assert(end&&!*end&&number>=3&&number<=INT32_MAX);device=fcntl((int)number,F_DUPFD_CLOEXEC,0);}
 else device=open("/dev/kgsl-3d0",O_RDWR|O_CLOEXEC);
 struct kernel_fence_source s={.device=device};
 if(s.device<0){perror("real fence provider open");assert(s.device>=0);}
 struct vm_kgsl_source create={0};int result=ioctl(s.device,VM_KGSL_SOURCE_CREATE,&create);
 if(result){perror("real fence source create");assert(result==0);}s.id=create.id;assert(s.id);return s;
}
static int kernel_fence_create(struct kernel_fence_source s){
 struct vm_kgsl_fence create={.id=s.id,.fd=-1};int result=ioctl(s.device,VM_KGSL_FENCE_CREATE,&create);
 if(result){perror("real sync_file create");assert(result==0);}assert(create.fd>=0);assert(fcntl(create.fd,F_SETFD,FD_CLOEXEC)==0);return create.fd;
}
static int kernel_fence_status(int fd){struct sync_file_info info={0};assert(ioctl(fd,SYNC_IOC_FILE_INFO,&info)==0);return info.status;}
static void kernel_fence_signal(struct kernel_fence_source s,int fd){
 struct vm_kgsl_fence signal={.id=s.id,.fd=fd};assert(ioctl(s.device,VM_KGSL_FENCE_SIGNAL,&signal)==0);
}
static void kernel_fence_source_close(struct kernel_fence_source s){struct vm_kgsl_source destroy={.id=s.id};assert(ioctl(s.device,VM_KGSL_SOURCE_DESTROY,&destroy)==0);assert(close(s.device)==0);}
#endif
