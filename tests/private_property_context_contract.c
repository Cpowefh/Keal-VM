/* Fail-closed ABI/initialization guards: no ELF instructions or host identity patching. */
#define _GNU_SOURCE 1
#include "../host-app/src/main/cpp/guest_property_context.h"
#include <assert.h>
#include <dlfcn.h>
#include <dirent.h>
#include <time.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
static int pipefd[2];
static void *hold_thread(void *arg){(void)arg;char byte;(void)read(pipefd[0],&byte,1);return NULL;}
static unsigned kernel_task_count(void){DIR *d=opendir("/proc/self/task");assert(d);struct dirent *entry;unsigned count=0;while((entry=readdir(d)))if(entry->d_name[0]>='0'&&entry->d_name[0]<='9')count++;closedir(d);return count;}
static long long monotonic_ns(void){struct timespec t;assert(!clock_gettime(CLOCK_MONOTONIC,&t));return (long long)t.tv_sec*1000000000+t.tv_nsec;}

int main(int argc,char **argv){
 assert(argc==2);void *area=mmap(NULL,GP_AREA_SIZE,PROT_READ|PROT_WRITE,MAP_SHARED|MAP_ANONYMOUS,-1,0);assert(area!=MAP_FAILED);assert(!gp_area_format(area,GP_AREA_SIZE));struct gp_area *a=area;
 a->magic^=1;errno=0;assert(gp_context_attach(area,GP_AREA_SIZE)==-1&&errno==EPROTO&&!gp_native());a->magic^=1;
 errno=0;assert(gp_context_attach(area,GP_AREA_SIZE-4096)==-1&&errno==EPROTO&&!gp_native());
 if(!strcmp(argv[1],"host-rejection")){
  void *libc=dlopen("libc.so",RTLD_NOW|RTLD_NOLOAD);assert(libc);int (*get)(const char*,char*)=dlsym(libc,"__system_property_get");assert(get);char before[PROP_VALUE_MAX],after[PROP_VALUE_MAX];get("ro.build.version.sdk",before);
  errno=0;assert(gp_context_attach(area,GP_AREA_SIZE)==-1&&errno==ELIBBAD&&!gp_native());get("ro.build.version.sdk",after);assert(!strcmp(before,after));puts("PRIVATE_PROPERTY_WRONG_LIBC_REJECTED_HOST_CONTEXT_UNCHANGED");
 }else{
  assert(!pipe(pipefd));pthread_t thread;assert(!pthread_create(&thread,NULL,hold_thread,NULL));errno=0;assert(gp_context_attach(area,GP_AREA_SIZE)==-1&&errno==EBUSY&&!gp_native());assert(write(pipefd[1],"x",1)==1);assert(!pthread_join(thread,NULL));close(pipefd[0]);close(pipefd[1]);
  // pthread_join completion must not be treated as proof that /proc has
  // already reaped the worker's task entry. The PRODUCTION guard intentionally
  // checks the kernel task list. Wait for that real condition, boundedly,
  // instead of weakening the guard or adding an arbitrary fixed sleep.
  long long deadline=monotonic_ns()+2000000000LL;unsigned remaining;
  while((remaining=kernel_task_count())!=1&&monotonic_ns()<deadline)usleep(1000);
  assert(remaining==1&&!gp_native());
  errno=0;int attached=gp_context_attach(area,GP_AREA_SIZE);
  if(attached)fprintf(stderr,"PRIVATE_CONTEXT_VALID_ATTACH_FAILED errno=%d actual_kernel_tasks=%u\n",errno,kernel_task_count());
  assert(!attached);const struct gp_native_api *api=gp_native();assert(api);assert(!api->add("keal_vm.contract",(unsigned)strlen("keal_vm.contract"),"real",4));char value[PROP_VALUE_MAX];assert(api->get("keal_vm.contract",value)==4&&!strcmp(value,"real"));puts("PRIVATE_PROPERTY_BAD_HEADER_AND_LATE_ATTACH_REJECTED_VALID_GUEST_ACCEPTED");
 }
 return 0;
}
