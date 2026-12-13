/* Original Keal-VM adapter for the fixed guest Bionic data-provider ABI.
 * Reuses the ORIGINAL ContextsPreSplit vtable and ORIGINAL Bionic property APIs.
 * Only the guest process's writable property-context data is changed; no ELF
 * bytes, executable pages, UID, stat ownership, SELinux or permission results
 * are patched. Unsupported build/ABI or multi-threaded late attachment fails.
 *
 * The private property file is honestly App-owned, not root-owned. Instead of
 * lying to Bionic's root-owned /dev reader checks, an authenticated private
 * provider supplies a verified mapping in this cooperative application realm.
 * This is NOT a hostile-native-code sandbox or a full Android permission model.
 */
#define _GNU_SOURCE 1
#include "guest_property_context.h"
#include <dirent.h>
#include <dlfcn.h>
#include <elf.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
/* Verified against actual original ELF local symbols, instructions and AOSP headers.
 * Build-ID gate is mandatory BEFORE any data-context write. */
static const unsigned char expected_build_id[]={0xe9,0x81,0x8c,0xa8,0x1d,0xb5,0xb8,0x1b,0x81,0xdb,0xc5,0x95,0xf7,0x3f,0x7d,0x87};
#define GP_LIBC_INIT 0x75518u
#define GP_SYSPROPS 0xe7a20u
#define GP_PRE_SPLIT_VTABLE 0xd0260u
#define GP_PA_SIZE 0xe5810u
#define GP_PA_DATA_SIZE 0xe5818u
#define GP_CONTEXT_OFFSET 0x480u
#define GP_APPCOMPAT_OFFSET 0x488u
#define GP_INITIALIZED_OFFSET 0x490u
static struct {uintptr_t *vptr;void *area;} private_context;
static struct gp_native_api api;
static unsigned char *mapping;
static size_t mapping_size;
static void *libc_handle;
static int correct_build(unsigned char *base){
 const Elf64_Ehdr *e=(const Elf64_Ehdr*)base;
 if(memcmp(e->e_ident,ELFMAG,SELFMAG)||e->e_ident[EI_CLASS]!=ELFCLASS64||e->e_ident[EI_DATA]!=ELFDATA2LSB||e->e_machine!=EM_AARCH64||e->e_phentsize!=sizeof(Elf64_Phdr)||e->e_phnum>64||e->e_phoff>4096)return 0;
 const Elf64_Phdr *ph=(const Elf64_Phdr*)(base+e->e_phoff);
 for(unsigned i=0;i<e->e_phnum;i++)if(ph[i].p_type==PT_NOTE&&ph[i].p_filesz<65536){
  const unsigned char *p=base+ph[i].p_vaddr,*end=p+ph[i].p_filesz;
  while((size_t)(end-p)>=sizeof(Elf64_Nhdr)){
   Elf64_Nhdr note;memcpy(&note,p,sizeof(note));p+=sizeof(note);
   size_t ns=(note.n_namesz+3u)&~3u,ds=(note.n_descsz+3u)&~3u;
   if(ns>(size_t)(end-p)||ds>(size_t)(end-p)-ns)break;
   if(note.n_type==NT_GNU_BUILD_ID&&note.n_namesz==4&&!memcmp(p,"GNU",4)&&note.n_descsz==sizeof(expected_build_id)&&!memcmp(p+ns,expected_build_id,sizeof(expected_build_id)))return 1;
   p+=ns+ds;
  }
 }
 return 0;
}
static int single_threaded(void){DIR *d=opendir("/proc/self/task");if(!d)return 0;unsigned n=0;struct dirent *e;while((e=readdir(d)))if(e->d_name[0]>='0'&&e->d_name[0]<='9')n++;closedir(d);return n==1;}
int gp_area_format(void *area,size_t size){
 if(!area||size!=GP_AREA_SIZE){errno=EINVAL;return -1;}
 memset(area,0,size);struct gp_area *a=area;a->used=20+92;a->magic=GP_AREA_MAGIC;a->version=GP_AREA_VERSION;
 a->reserved[0]=GP_SCHEMA_MAGIC;a->reserved[1]=GP_SCHEMA_VERSION;a->reserved[2]=(uint32_t)size;atomic_init(&a->serial,0);return 0;
}
int gp_context_attach(void *area,size_t size){
 if(mapping){if(mapping==area&&mapping_size==size)return 0;errno=EALREADY;return -1;}
 struct gp_area *a=area;
 if(!area||size!=GP_AREA_SIZE||((uintptr_t)area&7)||a->magic!=GP_AREA_MAGIC||a->version!=GP_AREA_VERSION||a->used<112||a->used>size-128||a->reserved[0]!=GP_SCHEMA_MAGIC||a->reserved[1]!=GP_SCHEMA_VERSION||a->reserved[2]!=size){errno=EPROTO;return -1;}
 if(!single_threaded()){errno=EBUSY;return -1;}
 libc_handle=dlopen("libc.so",RTLD_NOW|RTLD_NOLOAD);if(!libc_handle){errno=ELIBBAD;return -1;}
 void *init=dlsym(libc_handle,"__system_properties_init");Dl_info info;
 if(!init||!dladdr(init,&info)||!info.dli_fbase){errno=ELIBBAD;return -1;}
 unsigned char *base=info.dli_fbase;
 if((unsigned char*)init!=base+GP_LIBC_INIT||!correct_build(base)){errno=ELIBBAD;return -1;}
 // Verify actual Find/AreaSerial load instructions, not just an assumed C++ size.
 uint32_t op;memcpy(&op,base+0x5a9e4,4);if(op!=0xf9424000u){errno=ELIBBAD;return -1;}
 memcpy(&op,base+0x5a9d0,4);if(op!=0x39524008u){errno=ELIBBAD;return -1;}
#define LOAD(member,symbol) do{*(void**)(&api.member)=dlsym(libc_handle,symbol);if(!api.member){errno=ELIBBAD;return -1;}}while(0)
 LOAD(find,"__system_property_find");LOAD(get,"__system_property_get");LOAD(read,"__system_property_read");LOAD(read_callback,"__system_property_read_callback");LOAD(serial,"__system_property_serial");LOAD(area_serial,"__system_property_area_serial");LOAD(find_nth,"__system_property_find_nth");LOAD(foreach,"__system_property_foreach");LOAD(wait,"__system_property_wait");LOAD(wait_any,"__system_property_wait_any");LOAD(add,"__system_property_add");LOAD(update,"__system_property_update");
#undef LOAD
 private_context.vptr=(uintptr_t*)(base+GP_PRE_SPLIT_VTABLE+16);private_context.area=area;
 if(private_context.vptr[3]!=(uintptr_t)(base+0x5b61c)||private_context.vptr[4]!=(uintptr_t)(base+0x5b61c)){errno=ELIBBAD;return -1;}
 // Bootstrap-only publication; old host mappings are deliberately NOT unmapped,
 // so foreign opaque handles may still be identified/rebound safely by the shim.
 *(size_t*)(base+GP_PA_SIZE)=size;*(size_t*)(base+GP_PA_DATA_SIZE)=size-128;
 unsigned char *system=base+GP_SYSPROPS;
 *(void**)(system+GP_APPCOMPAT_OFFSET)=NULL;
 atomic_thread_fence(memory_order_release);*(void**)(system+GP_CONTEXT_OFFSET)=&private_context;*(unsigned char*)(system+GP_INITIALIZED_OFFSET)=1;
 mapping=area;mapping_size=size;
 fprintf(stderr,"GUEST_PROPERTY_NATIVE_CONTEXT_READY build_id=e9818ca81db5b81b81dbc595f73f7d87 uid=%u original_bionic_read_write_wait=yes guest_ELF_unchanged=yes\n",(unsigned)getuid());fflush(stderr);
 return 0;
}
const struct gp_native_api *gp_native(void){return mapping?&api:NULL;}
int gp_context_contains(const prop_info *pi){uintptr_t p=(uintptr_t)pi,b=(uintptr_t)mapping;return mapping&&p>=b+128&&p<=b+mapping_size-97;}
const char *gp_context_build_id(void){return "e9818ca81db5b81b81dbc595f73f7d87";}
