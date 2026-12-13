/* Pinned original mapper/allocator passthrough, explicit opt-in only.
 * No HIDL registry, Binder-domain bridging, fabricated objects or ELF patches.
 * AArch64 Itanium sp<T> return ABI is verified against the fixed guest ELFs.
 * Keep original DSO handles for process lifetime: live original vtables require
 * their backing library. pthread_once prevents repeated lookup dlopen leaks.
 * This enables buffer/EGL operations, NOT composer/display/Android readiness. */
#define _GNU_SOURCE 1
#include <dlfcn.h>
#include <elf.h>
#include <errno.h>
#include <link.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/system_properties.h>
extern const char *guest_boot_environment(const char *);
struct pin {void *base;const unsigned char *id;size_t size;int matched;};
static int check_pin(struct dl_phdr_info *image,size_t unused,void *opaque){
 (void)unused;struct pin *pin=opaque;if((void*)image->dlpi_addr!=pin->base)return 0;
 for(unsigned i=0;i<image->dlpi_phnum;i++)if(image->dlpi_phdr[i].p_type==PT_NOTE){
  const unsigned char *p=(const void*)(image->dlpi_addr+image->dlpi_phdr[i].p_vaddr),*end=p+image->dlpi_phdr[i].p_memsz;
  while((size_t)(end-p)>=sizeof(Elf64_Nhdr)){
   Elf64_Nhdr n;memcpy(&n,p,sizeof(n));p+=sizeof(n);size_t names=((size_t)n.n_namesz+3)&~(size_t)3,desc=((size_t)n.n_descsz+3)&~(size_t)3;
   if(names>(size_t)(end-p)||desc>(size_t)(end-p)-names)break;
   if(n.n_type==NT_GNU_BUILD_ID&&n.n_namesz==4&&!memcmp(p,"GNU",4)&&n.n_descsz==pin->size&&!memcmp(p+names,pin->id,pin->size))pin->matched=1;
   p+=names+desc;
  }
 }
 return 1;
}
static int pinned(void *fn,const unsigned char *id,size_t size){Dl_info info;if(!fn||!dladdr(fn,&info))return 0;struct pin p={info.dli_fbase,id,size,0};dl_iterate_phdr(check_pin,&p);return p.matched;}

struct original_graphics {
 const char *interface_name,*symbol,*factory_path,*factory_symbol,*kind;
 unsigned char interface_id[16],factory_id[16];
 void *interface_handle,*factory_handle,*original;
 void *(*factory)(const char *);
};
static struct original_graphics modules[2]={
 {"android.hardware.graphics.mapper@2.0.so",
  "_ZN7android8hardware8graphics6mapper4V2_07IMapper10getServiceERKNSt3__112basic_stringIcNS5_11char_traitsIcEENS5_9allocatorIcEEEEb",
  "/vendor/lib64/hw/android.hardware.graphics.mapper@2.0-impl-2.1.so","HIDL_FETCH_IMapper","mapper",
  {0x6e,0x13,0x6c,0x33,0xc7,0x5c,0x52,0x9d,0xeb,0x67,0x56,0x42,0xee,0xf1,0x76,0xb5},
  {0x07,0xa9,0x9a,0x4f,0xa6,0xac,0xb5,0x66,0x40,0x97,0x55,0x3d,0x8b,0xfc,0x97,0xec}},
 {"android.hardware.graphics.allocator@2.0.so",
  "_ZN7android8hardware8graphics9allocator4V2_010IAllocator10getServiceERKNSt3__112basic_stringIcNS5_11char_traitsIcEENS5_9allocatorIcEEEEb",
  "/vendor/lib64/hw/android.hardware.graphics.allocator@2.0-impl.so","HIDL_FETCH_IAllocator","allocator",
  {0xbc,0x84,0x72,0x37,0x5a,0x8f,0xb4,0xe7,0xfd,0xe9,0x56,0x4f,0x21,0xf9,0xb3,0x03},
  {0xc6,0xc3,0xe7,0x40,0xbe,0xb5,0x2a,0x83,0xbb,0x91,0xef,0x3f,0x5a,0x70,0xec,0x22}}
};
static pthread_once_t interface_once[2]={PTHREAD_ONCE_INIT,PTHREAD_ONCE_INIT};
static pthread_once_t factory_once[2]={PTHREAD_ONCE_INIT,PTHREAD_ONCE_INIT};
static pthread_once_t helpers_once=PTHREAD_ONCE_INIT;
static void *cpp_handle,*utils_handle,*gralloc_handle;
static int (*original_compare)(const void *,const char *);
static void (*original_inc)(const void *,const void *);
static int helpers_valid;
static void load_interface(unsigned index){
 struct original_graphics *m=&modules[index];
 m->interface_handle=dlopen(m->interface_name,RTLD_NOW|RTLD_LOCAL);
 if(m->interface_handle)m->original=dlsym(m->interface_handle,m->symbol);
}
static void load_factory(unsigned index){
 struct original_graphics *m=&modules[index];
 m->factory_handle=dlopen(m->factory_path,RTLD_NOW|RTLD_LOCAL);
 if(m->factory_handle)m->factory=(void *(*)(const char *))dlsym(m->factory_handle,m->factory_symbol);
}
static void mapper_interface(void){load_interface(0);}
static void allocator_interface(void){load_interface(1);}
static void mapper_factory(void){load_factory(0);}
static void allocator_factory(void){load_factory(1);}
static void load_helpers(void){
 static const unsigned char cpp_id[]={0x46,0x68,0x83,0x7a,0x29,0xaf,0xdd,0x9f,0xdb,0xa5,0x31,0xa2,0x39,0xfb,0xfb,0x96,0x52,0x80,0xcc,0x24};
 static const unsigned char utils_id[]={0xf0,0xcc,0x7d,0xb2,0x27,0x78,0x98,0x43,0x3e,0x54,0xf3,0xfd,0xff,0x55,0x3a,0x70};
 static const unsigned char gralloc_id[]={0x36,0xa6,0xfa,0x3e,0x7c,0xb1,0x8a,0x0a,0xb5,0xe6,0x4b,0x05,0xa6,0x97,0xed,0x03};
 cpp_handle=dlopen("libc++.so",RTLD_NOW|RTLD_LOCAL);utils_handle=dlopen("libutils.so",RTLD_NOW|RTLD_LOCAL);
 gralloc_handle=dlopen("/vendor/lib64/hw/gralloc.redroid.so",RTLD_NOW|RTLD_LOCAL);
 if(cpp_handle)original_compare=(int (*)(const void*,const char*))dlsym(cpp_handle,"_ZNKSt3__112basic_stringIcNS_11char_traitsIcEENS_9allocatorIcEEE7compareEPKc");
 if(utils_handle)original_inc=(void (*)(const void*,const void*))dlsym(utils_handle,"_ZNK7android7RefBase9incStrongEPKv");
 void *gralloc_module=gralloc_handle?dlsym(gralloc_handle,"HMI"):NULL;
 helpers_valid=pinned((void*)original_compare,cpp_id,sizeof(cpp_id))&&pinned((void*)original_inc,utils_id,sizeof(utils_id))&&pinned(gralloc_module,gralloc_id,sizeof(gralloc_id));
}
__attribute__((visibility("hidden"))) void *guest_graphics_resolve(const void *name,int stub,void **out,int index){
 (void)stub;
 if(!out){errno=EFAULT;return NULL;}*out=NULL;
 if(index<0||index>1){errno=EINVAL;return NULL;}
 struct original_graphics *m=&modules[index];
 pthread_once(&interface_once[index],index?allocator_interface:mapper_interface);
 const char *enabled=guest_boot_environment("KEAL_VM_GRAPHICS_PASSTHROUGH");
 if(!enabled||strcmp(enabled,"1"))return m->original;
 char gralloc[PROP_VALUE_MAX];
 if(__system_property_get("ro.hardware.gralloc",gralloc)<=0||strcmp(gralloc,"redroid")){
  errno=ENOTSUP;fprintf(stderr,"GUEST_GRAPHICS_PASSTHROUGH_REJECTED kind=%s reason=unsupported-gralloc-profile\n",m->kind);return NULL;
 }
 pthread_once(&helpers_once,load_helpers);
 if(!helpers_valid||!pinned(m->original,m->interface_id,sizeof(m->interface_id))){
  errno=ENOTSUP;fprintf(stderr,"GUEST_GRAPHICS_PASSTHROUGH_REJECTED kind=%s reason=original-ABI-pin-mismatch\n",m->kind);return NULL;
 }
 if(!name||original_compare(name,"default"))return m->original;
 pthread_once(&factory_once[index],index?allocator_factory:mapper_factory);
 if(!pinned((void*)m->factory,m->factory_id,sizeof(m->factory_id))){
  errno=ENOTSUP;fprintf(stderr,"GUEST_GRAPHICS_PASSTHROUGH_REJECTED kind=%s reason=original-factory-unavailable-or-wrong-ELF\n",m->kind);return NULL;
 }
 void *object=m->factory("default");
 if(!object){errno=ENODEV;fprintf(stderr,"GUEST_GRAPHICS_PASSTHROUGH_REJECTED kind=%s reason=original-factory-returned-null\n",m->kind);return NULL;}
 const intptr_t *vtable=*(const intptr_t *const*)object;
 if(!pinned((void*)vtable,m->factory_id,sizeof(m->factory_id))){fprintf(stderr,"GUEST_GRAPHICS_PASSTHROUGH_FATAL kind=%s reason=unrecognized-original-vtable\n",m->kind);_Exit(126);}
 intptr_t offset=vtable[-3];
 if(offset<0||offset>4096){fprintf(stderr,"GUEST_GRAPHICS_PASSTHROUGH_FATAL kind=%s reason=invalid-original-virtual-base-offset\n",m->kind);_Exit(126);}
 original_inc((const unsigned char*)object+offset,out);*out=object;
 fprintf(stderr,"GUEST_GRAPHICS_ORIGINAL_PASSTHROUGH_READY kind=%s factory_original=yes real_refbase=yes HIDL_registry=no host_binder=no\n",m->kind);fflush(stderr);return NULL;
}
__asm__(
".text\n.p2align 2\n.global _ZN7android8hardware8graphics6mapper4V2_07IMapper10getServiceERKNSt3__112basic_stringIcNS5_11char_traitsIcEENS5_9allocatorIcEEEEb\n"
".type _ZN7android8hardware8graphics6mapper4V2_07IMapper10getServiceERKNSt3__112basic_stringIcNS5_11char_traitsIcEENS5_9allocatorIcEEEEb,%function\n"
"_ZN7android8hardware8graphics6mapper4V2_07IMapper10getServiceERKNSt3__112basic_stringIcNS5_11char_traitsIcEENS5_9allocatorIcEEEEb:\n"
"bti c\nstp x29,x30,[sp,#-48]!\nmov x29,sp\nstp x0,x1,[sp,#16]\nstr x8,[sp,#32]\nmov x2,x8\nmov w3,#0\nbl guest_graphics_resolve\nmov x16,x0\nldp x0,x1,[sp,#16]\nldr x8,[sp,#32]\nldp x29,x30,[sp],#48\ncbz x16,1f\nbr x16\n1: ret\n");

__asm__(
".text\n.p2align 2\n.global _ZN7android8hardware8graphics9allocator4V2_010IAllocator10getServiceERKNSt3__112basic_stringIcNS5_11char_traitsIcEENS5_9allocatorIcEEEEb\n"
".type _ZN7android8hardware8graphics9allocator4V2_010IAllocator10getServiceERKNSt3__112basic_stringIcNS5_11char_traitsIcEENS5_9allocatorIcEEEEb,%function\n"
"_ZN7android8hardware8graphics9allocator4V2_010IAllocator10getServiceERKNSt3__112basic_stringIcNS5_11char_traitsIcEENS5_9allocatorIcEEEEb:\n"
"bti c\nstp x29,x30,[sp,#-48]!\nmov x29,sp\nstp x0,x1,[sp,#16]\nstr x8,[sp,#32]\nmov x2,x8\nmov w3,#1\nbl guest_graphics_resolve\nmov x16,x0\nldp x0,x1,[sp,#16]\nldr x8,[sp,#32]\nldp x29,x30,[sp],#48\ncbz x16,1f\nbr x16\n1: ret\n");
