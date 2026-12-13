/* Test-only native API check. Never packaged as an Android executable. */
#define _GNU_SOURCE 1
#include <assert.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/system_properties.h>
#include <unistd.h>
static char received_key[256],received_value[4096];
static uint32_t received_serial;
static void received(void *ignored,const char *key,const char *value,uint32_t serial){(void)ignored;received_serial=serial;assert(!(serial&1));snprintf(received_key,sizeof(received_key),"%s",key);snprintf(received_value,sizeof(received_value),"%s",value);}
int main(int argc,char **argv){
 if(argc>1&&!strcmp(argv[1],"--binder")){int fd=open("/dev/binder",O_RDWR);if(fd>=0)close(fd);return 99;}
 setenv("ro.build.version.sdk","34",1);
 const prop_info *p=__system_property_find("ro.build.version.sdk");assert(p);
 __system_property_read_callback(p,received,NULL);assert(!strcmp(received_key,"ro.build.version.sdk"));assert(!strcmp(received_value,"35"));assert(received_serial==__system_property_serial(p));
 void *libc=dlopen("libc.so",RTLD_NOW);assert(libc);
 void (*original)(const prop_info*,void(*)(void*,const char*,const char*,uint32_t),void*)=dlsym(libc,"__system_property_read_callback");assert(original);
 original(p,received,NULL);assert(!strcmp(received_key,"ro.build.version.sdk")&&!strcmp(received_value,"35"));
 p=__system_property_find("ro.build.version.known_codenames");assert(p);original(p,received,NULL);assert(strlen(received_value)>92&&strstr(received_value,"VanillaIceCream"));
 char legacy[PROP_VALUE_MAX];assert(__system_property_get("ro.build.version.sdk",legacy)==2&&!strcmp(legacy,"35"));
 assert(!__system_property_find("keal_vm.definitely.missing.key"));
 errno=0;assert(__system_property_set("sys.boot_completed","1")==-1&&errno==EROFS);
 assert(!__system_property_find("sys.boot_completed"));
 puts("BOOT_NATIVE_CONTRACT_OK: real bionic callback reads guest opaque records and long values; env override ignored; writes refused; no forged boot_completed");return 0;
}
