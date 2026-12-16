/* Stop while the actual Rust stream decoder owns a live gzip handle and
 * partial output. A link-only read observer removes races with fast storage. */
#define _GNU_SOURCE 1
#include <assert.h>
#include <zlib.h>
#include "../host-app/src/main/cpp/vm_boot.c"
extern int boot_unpack_archive(const char *,const char *);
extern int __real_gzread(gzFile,void *,unsigned);
static int active=1;
static unsigned long long consumed;
int __wrap_gzread(gzFile stream,void *out,unsigned bytes){
 int n=__real_gzread(stream,out,bytes);
 if(n>0)consumed+=(unsigned)n;
 if(active&&consumed>=131072){
  active=0;
  assert(!boot_active&&!owned_boot_pid);
  Java_keal_vm_GuestRuntime_nativeStopBootAttempt(NULL,NULL);
 }
 return n;
}
static unsigned open_count(void){
 DIR *d=opendir("/proc/self/fd");assert(d);unsigned count=0;
 while(readdir(d))count++;
 assert(!closedir(d));return count;
}
int main(int argc,char **argv){
 assert(argc==4);unsigned base=open_count();
 Java_keal_vm_GuestRuntime_nativeResetBootCancellation(NULL,NULL);
 assert(!keal_vm_boot_cancel);
 int status=boot_unpack_archive(argv[1],argv[2]);int error=errno;
 assert(!active&&status==-1&&error==ECANCELED&&keal_vm_boot_cancel);
 assert(consumed<1048576&&open_count()==base);
 unsigned long long stopped_at=consumed;consumed=0;
 Java_keal_vm_GuestRuntime_nativeResetBootCancellation(NULL,NULL);
 assert(!keal_vm_boot_cancel&&boot_unpack_archive(argv[1],argv[3])==1);
 assert(consumed>=1048576&&open_count()==base);
 printf("UNPACK_STOP_OK after_bytes=%llu ECANCELED=yes reset_and_retry=yes fd_baseline=yes\n",stopped_at);
 return 0;
}
