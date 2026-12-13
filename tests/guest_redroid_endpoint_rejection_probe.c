/* Fixed original HWC lifecycle rejects mismatched endpoint ownership BEFORE
 * shutdown; restores honest env and proves the real worker can still be joined.
 * Does not patch/replace guest ELF or pretend UID/chown success. */
#define _GNU_SOURCE 1
#include <assert.h>
#include <dlfcn.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
struct device {uint32_t tag,version;void *module;uint64_t reserved[12];int (*close)(void*);};
struct methods {int (*open)(const void*,const char*,struct device**);};
struct module {uint32_t tag;uint16_t version,hal;const char *id,*name,*author;struct methods *methods;void *dso;uint64_t reserved[25];};
int main(void){
 int (*prepare)(void*)=(void*)dlsym(RTLD_DEFAULT,"guest_redroid_stream_prepare_close");assert(prepare);void *lib=dlopen("/vendor/lib64/hw/hwcomposer.redroid.so",RTLD_NOW|RTLD_LOCAL);assert(lib);struct module *module=dlsym(lib,"HMI");assert(module);struct device *device=NULL;assert(module->methods->open(module,"composer",&device)==0&&device);
 /* Warm pinned original helpers under the true root; malformed close is
  * rejected before any listener lookup/shutdown. Changing root before lazy
  * DSO lookup would test missing-dependency rejection, not endpoint mismatch. */
 struct device wrong_device={.version=0x01010001,.module=module};assert(prepare(&wrong_device)==ENOTSUP);
 const char *root=getenv("KEAL_VM_GUEST_ROOT");assert(root);char *saved=strdup(root);assert(saved);char wrong[4096];snprintf(wrong,sizeof(wrong),"%s/wrong-owned-root",saved);assert(setenv("KEAL_VM_GUEST_ROOT",wrong,1)==0);int rejected=prepare(device);fprintf(stderr,"HWC_STREAM_ENDPOINT_REJECTED result=%d expected=%d\n",rejected,EACCES);assert(rejected==EACCES);assert(setenv("KEAL_VM_GUEST_ROOT",saved,1)==0);free(saved);
 assert(prepare(device)==0&&prepare(device)==0);assert(device->close(device)==0);
 puts("GUEST_REDROID_LIFETIME_CONTRACT_OK endpoint_mismatch=EACCES no_shutdown_before_rejection=yes restored_endpoint=original joined=yes close=real host_display=no desktop_verified=no");return 0;
}
