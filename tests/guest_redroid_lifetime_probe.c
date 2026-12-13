/* Original streaming HAL lifecycle and safe envelope contract. No desktop. */
#define _GNU_SOURCE 1
#include <android/hardware_buffer.h>
#include <assert.h>
#include <dlfcn.h>
#include <dirent.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <sys/system_properties.h>
#include <unistd.h>
struct device {uint32_t tag,version;void *module;uint64_t reserved[12];int (*close)(void*);};
struct methods {int (*open)(const void*,const char*,struct device**);};
struct module {uint32_t tag;uint16_t version,hal;const char *id,*name,*author;struct methods *methods;void *dso;uint64_t reserved[25];};
static unsigned count(const char *path){DIR *d=opendir(path);assert(d);unsigned n=0;struct dirent *e;while((e=readdir(d)))if(strcmp(e->d_name,".")&&strcmp(e->d_name,".."))n++;assert(closedir(d)==0);return n;}
int main(int argc,char **argv){
 setvbuf(stdout,NULL,_IONBF,0);int (*prepare)(void*)=(void*)dlsym(RTLD_DEFAULT,"guest_redroid_stream_prepare_close");int (*copy)(const void*,void*,size_t)=(void*)dlsym(RTLD_DEFAULT,"guest_redroid_stream_copy_handle");assert(prepare&&copy);
 if(argc>1&&!strcmp(argv[1],"disabled")){char wire[64];assert(prepare(NULL)==ENOTSUP&&copy(NULL,wire,sizeof(wire))==ENOTSUP);puts("GUEST_REDROID_LIFETIME_CONTRACT_OK enabled=no no_driver_open=yes no_worker_created=yes");return 0;}
 char enabled[PROP_VALUE_MAX];assert(__system_property_get("ro.boot.use_redroid_stream",enabled)>0&&!strcmp(enabled,"1"));
 assert(prepare(NULL)==EINVAL&&copy(NULL,NULL,64)==EINVAL);
 void *window=dlopen("libnativewindow.so",RTLD_NOW|RTLD_LOCAL);assert(window);__typeof__(&AHardwareBuffer_allocate) allocate=(void*)dlsym(window,"AHardwareBuffer_allocate");__typeof__(&AHardwareBuffer_release) release=(void*)dlsym(window,"AHardwareBuffer_release");const void *(*native)(const AHardwareBuffer*)=(void*)dlsym(window,"AHardwareBuffer_getNativeHandle");assert(allocate&&release&&native);
 AHardwareBuffer_Desc desc={.width=16,.height=16,.layers=1,.format=AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM,.usage=AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN|AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN};AHardwareBuffer *buffer=NULL;assert(allocate(&desc,&buffer)==0);const int32_t *actual=native(buffer);assert(actual&&actual[0]==12&&actual[1]==1&&actual[2]==8);
 long page=sysconf(_SC_PAGESIZE);assert(page>0);unsigned char *memory=mmap(NULL,(size_t)page*2,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);assert(memory!=MAP_FAILED);assert(mprotect(memory+page,(size_t)page,PROT_NONE)==0);memcpy(memory+page-48,actual,48);unsigned char wire[64];memset(wire,0xaa,sizeof(wire));assert(copy(memory+page-48,wire,64)==0);assert(!memcmp(wire,actual,48));for(unsigned i=48;i<64;i++)assert(wire[i]==0);assert(copy(actual,wire,63)==EMSGSIZE);int32_t invalid_header[]={12,1,7};assert(copy(invalid_header,wire,64)==ENOTSUP);assert(munmap(memory,(size_t)page*2)==0);release(buffer);
 void *library=dlopen("/vendor/lib64/hw/hwcomposer.redroid.so",RTLD_NOW|RTLD_LOCAL);assert(library);struct module *module=dlsym(library,"HMI");assert(module);struct device invalid={.version=0x01010001,.module=module,.close=NULL};assert(prepare(&invalid)==ENOTSUP);
 unsigned before_fds=0,before_threads=count("/proc/self/task");
 for(unsigned i=0;i<65;i++){
  struct device *device=NULL;assert(module->methods->open(module,"composer",&device)==0&&device);assert(prepare(device)==0);assert(prepare(device)==0);assert(device->close(device)==0);
  unsigned fds=count("/proc/self/fd"),threads=count("/proc/self/task"),drain=0;
  /* pthread_join already returned; kernel /proc task entry teardown may lag.
   * Still require the EXACT baseline within 200ms; no thread-count tolerance. */
  while(threads!=before_threads&&drain<200){struct timespec pause={.tv_nsec=1000000};nanosleep(&pause,NULL);threads=count("/proc/self/task");drain++;}
  assert(threads==before_threads);printf("LIFETIME_CYCLE index=%u fds=%u threads=%u baseline_fds=%u baseline_threads=%u\n",i,fds,threads,before_fds,before_threads);if(!i)before_fds=fds;else assert(fds==before_fds);
 }
 printf("GUEST_REDROID_LIFETIME_CONTRACT_OK enabled=yes real_open_close_cycles=65 double_prepare=idempotent original_join=real fds=%u threads=%u guardpage_source_bytes=48 wire_bytes=64 zero_tail=yes rejected_device=yes host_display=no desktop_verified=no\n",before_fds,before_threads);return 0;
}
