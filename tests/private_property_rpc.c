#define _GNU_SOURCE 1
#include <sys/system_properties.h>
#include <assert.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <errno.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
static const char *sync_key="keal_vm.test.sync",*stress_key="keal_vm.test.stress";
static void value_copy(void *cookie,const char *key,const char *value,uint32_t serial){(void)key;(void)serial;strcpy(cookie,value);}
static void checked_stress(void *cookie,const char *key,const char *value,uint32_t serial){(void)key;(void)serial;int *calls=cookie;assert(strlen(value)==91);assert(value[0]=='A'||value[0]=='B');for(int i=1;i<91;i++)assert(value[i]==value[0]);(*calls)++;}
static long long ns(void){struct timespec t;assert(!clock_gettime(CLOCK_MONOTONIC,&t));return (long long)t.tv_sec*1000000000+t.tv_nsec;}
int main(int argc,char **argv){
 assert(argc>=2);void *libc=dlopen("libc.so",RTLD_NOW|RTLD_NOLOAD);assert(libc);
 int (*native_get)(const char*,char*)=dlsym(libc,"__system_property_get");
 const prop_info *(*native_find)(const char*)=dlsym(libc,"__system_property_find");
 void (*native_read)(const prop_info*,void(*)(void*,const char*,const char*,uint32_t),void*)=dlsym(libc,"__system_property_read_callback");
 int (*native_sdk)(void)=dlsym(libc,"android_get_device_api_level");if(native_sdk)assert(native_sdk()==35);
 char value[PROP_VALUE_MAX];assert(native_get("ro.build.version.sdk",value)==2&&!strcmp(value,"35"));
 if(!strcmp(argv[1],"policy")){
  errno=0;assert(__system_property_set("ro.build.version.sdk","34")==-1&&errno==EROFS);assert(native_get("ro.build.version.sdk",value)==2&&!strcmp(value,"35"));
  errno=0;assert(__system_property_set("ctl.start","imaginary-service")==-1&&errno==ENOTSUP);
  errno=0;assert(__system_property_set("servicemanager.ready","false")==-1&&errno==EACCES);
  errno=0;assert(__system_property_set("invalid..name","x")==-1&&errno==EINVAL);
  errno=0;assert(__system_property_set("keal_vm.invalid_utf8","\300\200")==-1&&errno==EILSEQ);
  assert(!__system_property_set(sync_key,"initial"));char pattern[92];memset(pattern,'A',91);pattern[91]=0;assert(!__system_property_set(stress_key,pattern));
  assert(!__system_property_set("sys.keal_vm.temporary","session-only"));
  puts("PRIVATE_PROPERTY_POLICY_AND_ORIGINAL_SDK_OK");
 }else if(!strcmp(argv[1],"watch")){
  const prop_info *pi=native_find(sync_key);assert(pi);uint32_t serial=__system_property_serial(pi),new_serial=0;
  puts("PRIVATE_PROPERTY_WATCH_READY");fflush(stdout);struct timespec timeout={5,0};assert(__system_property_wait(pi,serial,&new_serial,&timeout));assert(new_serial!=serial);
  native_read(pi,value_copy,value);assert(!strcmp(value,"next"));assert(native_find(sync_key)==pi);puts("PRIVATE_PROPERTY_CACHED_NATIVE_HANDLE_WAIT_OK");
 }else if(!strcmp(argv[1],"write")){
  assert(!__system_property_set(sync_key,"next"));puts("PRIVATE_PROPERTY_CROSS_PROCESS_WRITE_OK");
 }else if(!strcmp(argv[1],"stress-reader")){
  const prop_info *pi=native_find(stress_key);assert(pi);int count=0;puts("PRIVATE_PROPERTY_STRESS_READER_READY");fflush(stdout);
  for(int i=0;i<100000;i++){native_read(pi,checked_stress,&count);if(!(i%100))usleep(30);}assert(count==100000);puts("PRIVATE_PROPERTY_ORIGINAL_BIONIC_UNTORN_READS_OK");
 }else if(!strcmp(argv[1],"stress-writer")){
  char pattern[92];pattern[91]=0;for(int i=0;i<600;i++){memset(pattern,i&1?'A':'B',91);assert(!__system_property_set(stress_key,pattern));}puts("PRIVATE_PROPERTY_STRESS_WRITER_OK");
 }else if(!strcmp(argv[1],"persist-write")){
  assert(argc==3);assert(!__system_property_set("persist.keal_vm.test",argv[2]));assert(native_get("persist.keal_vm.test",value)==(int)strlen(argv[2])&&!strcmp(value,argv[2]));puts("PRIVATE_PROPERTY_DURABLE_WRITE_OK");
 }else if(!strcmp(argv[1],"persist-fail")){
  assert(argc==3);errno=0;assert(__system_property_set("persist.keal_vm.test","must-not-publish")==-1&&(errno==EACCES||errno==EEXIST||errno==EROFS));assert(native_get("persist.keal_vm.test",value)==(int)strlen(argv[2])&&!strcmp(value,argv[2]));puts("PRIVATE_PROPERTY_IO_FAILURE_NO_PUBLISH_OK");
 }else if(!strcmp(argv[1],"persist-read")){
  assert(argc==3);assert(native_get("persist.keal_vm.test",value)==(int)strlen(argv[2])&&!strcmp(value,argv[2]));assert(!native_get("sys.keal_vm.temporary",value));puts("PRIVATE_PROPERTY_RESTART_PERSISTENCE_AND_SESSION_RESET_OK");
 }else if(!strcmp(argv[1],"memfd")){
  assert(!__system_property_set("sys.use_memfd","true"));
  void *utils=dlopen("libcutils.so",RTLD_NOW);if(!utils){fprintf(stderr,"REAL_SHARED_MEMORY_DLOPEN_ERROR %s\n",dlerror());return 72;}
  int (*create)(const char*,size_t)=dlsym(utils,"ashmem_create_region");int (*size)(int)=dlsym(utils,"ashmem_get_size_region");int (*protect)(int,int)=dlsym(utils,"ashmem_set_prot_region");assert(create&&size&&protect);
  int fd=create("keal_vm-real-shared-memory",4096);if(fd<0){perror("REAL_SHARED_MEMORY_CREATE_FAILED");return 73;}assert(size(fd)==4096);
  unsigned char *rw=mmap(NULL,4096,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);assert(rw!=MAP_FAILED);strcpy((char*)rw,"actual-shared-data");
  assert(!protect(fd,PROT_READ));errno=0;void *denied=mmap(NULL,4096,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);assert(denied==MAP_FAILED&&(errno==EPERM||errno==EACCES));
  const char *ro=mmap(NULL,4096,PROT_READ,MAP_SHARED,fd,0);assert(ro!=MAP_FAILED&&!strcmp(ro,"actual-shared-data"));
  int seals=fcntl(fd,F_GET_SEALS);assert(seals>=0&&(seals&0x10));printf("PRIVATE_ORIGINAL_ASHMEM_MEMFD_REAL_MAPPING_AND_SEALS_OK seals=0x%x\n",seals);munmap((void*)ro,4096);munmap(rw,4096);close(fd);
 }else if(!strcmp(argv[1],"timeout")){
  const prop_info *pi=native_find("ro.build.version.sdk");assert(pi);uint32_t serial=__system_property_serial(pi),next=0;struct timespec timeout={0,100000000};long long start=ns();assert(!__system_property_wait(pi,serial,&next,&timeout));long long elapsed=ns()-start;assert(elapsed>=90000000&&elapsed<1000000000);puts("PRIVATE_PROPERTY_REAL_FUTEX_TIMEOUT_OK");
 }else if(!strcmp(argv[1],"death")){
  puts("PRIVATE_PROPERTY_BACKEND_DEATH_READY");fflush(stdout);usleep(700000);assert(__system_property_set("keal_vm.after.death","not-committed")==-1);puts("PRIVATE_PROPERTY_BACKEND_DEATH_NOT_SUCCESS_OK");
 }else if(!strcmp(argv[1],"readonly")){
  const prop_info *pi=native_find("ro.build.version.sdk");assert(pi);long page=sysconf(_SC_PAGESIZE);uintptr_t start=(uintptr_t)pi&~((uintptr_t)page-1);
  errno=0;assert(mprotect((void*)start,(size_t)page,PROT_READ|PROT_WRITE)==-1&&errno==EACCES);puts("PRIVATE_PROPERTY_KERNEL_READONLY_PROTECTION_OK");
 }else if(!strcmp(argv[1],"watch-global")){
  assert(!native_find("keal_vm.test.created"));uint32_t serial=__system_property_area_serial(),next=0;puts("PRIVATE_PROPERTY_GLOBAL_WATCH_READY");fflush(stdout);struct timespec timeout={5,0};assert(__system_property_wait(NULL,serial,&next,&timeout));assert(next!=serial);assert(native_get("keal_vm.test.created",value)==7&&!strcmp(value,"created"));puts("PRIVATE_PROPERTY_NEW_KEY_GLOBAL_FUTEX_WAIT_OK");
 }else if(!strcmp(argv[1],"create")){
  assert(!__system_property_set("keal_vm.test.created","created"));puts("PRIVATE_PROPERTY_NEW_KEY_COMMIT_OK");
 }else return 2;
 fflush(stdout);return 0;
}
