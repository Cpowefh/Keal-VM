/* Exercises ORIGINAL guest Bionic APIs after the scoped private-context adapter. */
#define _GNU_SOURCE 1
#include "../host-app/src/main/cpp/guest_property_context.h"
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
static void copy_value(void *cookie,const char *key,const char *value,uint32_t serial){(void)key;(void)serial;strcpy(cookie,value);}
int main(int argc,char **argv){
 assert(argc==2);int fd=open(argv[1],O_RDWR|O_CREAT|O_EXCL|O_CLOEXEC,0600);assert(fd>=0);assert(!ftruncate(fd,GP_AREA_SIZE));
 void *area=mmap(NULL,GP_AREA_SIZE,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);assert(area!=MAP_FAILED);close(fd);
 assert(!gp_area_format(area,GP_AREA_SIZE));assert(!gp_context_attach(area,GP_AREA_SIZE));const struct gp_native_api *a=gp_native();assert(a);
 assert(!a->add("ro.build.version.sdk",20,"35",2));char value[PROP_VALUE_MAX];assert(a->get("ro.build.version.sdk",value)==2&&!strcmp(value,"35"));
 assert(!a->add("keal_vm.test.live",(unsigned)strlen("keal_vm.test.live"),"old",3));const prop_info *pi=a->find("keal_vm.test.live");assert(pi&&gp_context_contains(pi));uint32_t old=a->serial(pi);
 pid_t reader=fork();assert(reader>=0);
 if(!reader){assert(!mprotect(area,GP_AREA_SIZE,PROT_READ));struct timespec timeout={3,0};uint32_t serial;assert(a->wait(pi,old,&serial,&timeout));a->read_callback(pi,copy_value,value);assert(!strcmp(value,"new"));assert(a->find("keal_vm.test.live")==pi);puts("PRIVATE_PROPERTY_ORIGINAL_BIONIC_SHARED_WAIT_OK");fflush(stdout);_exit(0);}
 usleep(100000);assert(!a->update((prop_info*)pi,"new",3));int status;assert(waitpid(reader,&status,0)==reader&&WIFEXITED(status)&&!WEXITSTATUS(status));
 assert(a->serial(pi)!=old);puts("PRIVATE_PROPERTY_NATIVE_CONTEXT_ORIGINAL_ABI_OK");return 0;
}
