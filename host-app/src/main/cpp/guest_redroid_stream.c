/* Fixed-image original Redroid HWC streaming lifetime adaptation.
 * Explicit caller-owned prepare-close, NOT a global std::thread destructor hook.
 * No guest ELF patch, fake chown, detached/leaked worker or swallowed terminate.
 * Caller MUST serialize presentation vs close and invoke original device close
 * (or original HWC2On1Adapter destructor) after this function returns zero.
 * This does not implement/register IComposer or establish an Android display.
 */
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
#include <stddef.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/system_properties.h>
#include "guest_redroid_stream.h"
extern const char *guest_boot_environment(const char *);
struct original_hw_device {uint32_t tag,version;void *module;uint64_t reserved[12];int (*close)(void*);};
_Static_assert(sizeof(struct original_hw_device)==120,"pinned original arm64 hw_device");
_Static_assert(sizeof(pthread_t)==8,"pinned original arm64 native thread handle");
struct image_pin {void *base;const unsigned char *id;size_t id_size;int valid;};
static int build_id_callback(struct dl_phdr_info *image,size_t size,void *opaque){
 (void)size;struct image_pin *p=opaque;if((void*)image->dlpi_addr!=p->base)return 0;
 for(unsigned i=0;i<image->dlpi_phnum;i++)if(image->dlpi_phdr[i].p_type==PT_NOTE){
  const unsigned char *at=(const void*)(image->dlpi_addr+image->dlpi_phdr[i].p_vaddr),*end=at+image->dlpi_phdr[i].p_memsz;
  while((size_t)(end-at)>=sizeof(Elf64_Nhdr)){
   Elf64_Nhdr n;memcpy(&n,at,sizeof(n));at+=sizeof(n);size_t names=((size_t)n.n_namesz+3)&~(size_t)3,desc=((size_t)n.n_descsz+3)&~(size_t)3;
   if(names>(size_t)(end-at)||desc>(size_t)(end-at)-names)break;
   if(n.n_type==NT_GNU_BUILD_ID&&n.n_namesz==4&&!memcmp(at,"GNU",4)&&n.n_descsz==p->id_size&&!memcmp(at+names,p->id,p->id_size))p->valid=1;
   at+=names+desc;
  }
 }
 return 1;
}
static int pinned_symbol(void *symbol,const unsigned char *id,size_t size){Dl_info info;if(!symbol||!dladdr(symbol,&info))return 0;struct image_pin p={info.dli_fbase,id,size,0};dl_iterate_phdr(build_id_callback,&p);return p.valid;}
static pthread_once_t helpers_once=PTHREAD_ONCE_INIT;
static void *crypto_handle,*thread_handle;
static unsigned char *(*original_sha256)(const unsigned char*,size_t,unsigned char*);
static void (*original_thread_join)(void*);
static int helpers_ready;
static void load_helpers(void){
 static const unsigned char crypto_id[]={0x20,0xab,0x43,0xab,0xa4,0xa8,0x96,0x6a,0x84,0xb2,0x46,0xd9,0x25,0xe7,0xf7,0x12};
 static const unsigned char thread_id[]={0xfc,0xc2,0x46,0xcb,0xb3,0x73,0xc5,0xed,0xee,0x63,0x4b,0x11,0x7c,0x4b,0x45,0x64,0xcc,0x9b,0xec,0xf3};
 crypto_handle=dlopen("/apex/com.android.conscrypt/lib64/libcrypto.so",RTLD_NOW|RTLD_LOCAL);
 thread_handle=dlopen("/vendor/lib64/libc++_shared.so",RTLD_NOW|RTLD_LOCAL);
 if(crypto_handle)original_sha256=(void*)dlsym(crypto_handle,"SHA256");
 if(thread_handle)original_thread_join=(void*)dlsym(thread_handle,"_ZNSt6__ndk16thread4joinEv");
 helpers_ready=pinned_symbol((void*)original_sha256,crypto_id,sizeof(crypto_id))&&pinned_symbol((void*)original_thread_join,thread_id,sizeof(thread_id));
}
struct immutable_pin {void *base;int valid;};
static int hash_matches(const void *start,size_t size,const char *expected){unsigned char digest[32];char hex[65];if(!original_sha256(start,size,digest))return 0;for(unsigned i=0;i<32;i++)snprintf(hex+i*2,3,"%02x",digest[i]);return !strcmp(hex,expected);}
static int immutable_callback(struct dl_phdr_info *image,size_t size,void *opaque){
 (void)size;struct immutable_pin *pin=opaque;if((void*)image->dlpi_addr!=pin->base)return 0;
 unsigned found=0,writable_layout=0;
 for(unsigned i=0;i<image->dlpi_phnum;i++){
  const ElfW(Phdr) *p=&image->dlpi_phdr[i];if(p->p_type!=PT_LOAD)continue;
  if(p->p_flags&PF_W){if(p->p_vaddr==0xe370&&p->p_memsz==0x970)writable_layout=1;continue;}
  const char *expected=NULL;
  if(p->p_vaddr==0&&p->p_memsz==0x460c&&p->p_filesz==0x460c&&p->p_flags==PF_R)expected="133a8e1b37e600a922ea0956844b8749eb626fb0cd94a9f3c5113eca704c6f8d";
  else if(p->p_vaddr==0x5610&&p->p_memsz==0x6720&&p->p_filesz==0x6720&&p->p_flags==(PF_R|PF_X))expected="f6affdb193dd1f049aadaaa3a148cd62faf8a9f1ff2f4c2513524d1aea51d222";
  if(!expected||!hash_matches((void*)(image->dlpi_addr+p->p_vaddr),(size_t)p->p_memsz,expected))return 1;
  found++;
 }
 pin->valid=found==2&&writable_layout;return 1;
}
/* Validate the actual original module BEFORE any pinned HAL method call.
 * Accept only a dlsym HMI address belonging to the fixed immutable image. */
int guest_redroid_stream_validate_module(const void *module){
 const char *enabled=guest_boot_environment("KEAL_VM_REDROID_STREAM_LIFETIME");
 if(!enabled||strcmp(enabled,"1"))return ENOTSUP;
 Dl_info image;if(!module||!dladdr(module,&image))return EINVAL;
 pthread_once(&helpers_once,load_helpers);if(!helpers_ready)return ENOTSUP;
 struct immutable_pin pin={image.dli_fbase,0};dl_iterate_phdr(immutable_callback,&pin);
 if(!pin.valid||module!=(unsigned char*)image.dli_fbase+0xe378)return ENOTSUP;
 return 0;
}

/* Return a positive errno on rejection/failure; zero means the original accept
 * worker was really joined, NOT that the raw HAL device has been freed. */
int guest_redroid_stream_prepare_close(void *opaque){
 const char *enabled=guest_boot_environment("KEAL_VM_REDROID_STREAM_LIFETIME");
 if(!enabled||strcmp(enabled,"1"))return ENOTSUP;
 if(!opaque)return EINVAL;
 struct original_hw_device *device=opaque;Dl_info image;
 if(!device->module||device->version!=0x01010001||!dladdr(device->module,&image))return ENOTSUP;
 pthread_once(&helpers_once,load_helpers);if(!helpers_ready)return ENOTSUP;
 struct immutable_pin pin={image.dli_fbase,0};dl_iterate_phdr(immutable_callback,&pin);
 if(!pin.valid||(void*)device->close!=(unsigned char*)image.dli_fbase+0x596c||
    device->module!=(unsigned char*)image.dli_fbase+0xe378){
  fprintf(stderr,"GUEST_REDROID_STREAM_REJECTED reason=original-image-pin-or-device-mismatch\n");return ENOTSUP;
 }
 unsigned char *server=*(unsigned char**)((unsigned char*)image.dli_fbase+0xe498);
 if(!server)return 0; /* stream-disabled original device, no accept worker */
 pthread_t worker;memcpy(&worker,server+0x20,sizeof(worker));if(!worker)return 0;
 void *listener=*(void**)server;
 if(!listener)return EPROTO;
 const void *const *vtable=*(const void*const*const*)listener;
 if(vtable[2]!=(unsigned char*)image.dli_fbase+0x6c54)return EPROTO;
 int fd;memcpy(&fd,(unsigned char*)listener+8,sizeof(fd));
 int accepting=0;socklen_t accepting_size=sizeof(accepting);
 if(getsockopt(fd,SOL_SOCKET,SO_ACCEPTCONN,&accepting,&accepting_size)||!accepting)return EPROTO;
 struct sockaddr_un address;memset(&address,0,sizeof(address));socklen_t address_size=sizeof(address);
 if(getsockname(fd,(struct sockaddr*)&address,&address_size)||address.sun_family!=AF_UNIX||
    address_size<=offsetof(struct sockaddr_un,sun_path)||!memchr(address.sun_path,0,sizeof(address.sun_path)))return EPROTO;
 const char *root=guest_boot_environment("KEAL_VM_GUEST_ROOT");char expected[sizeof(address.sun_path)];
 if(!root||snprintf(expected,sizeof(expected),"%s/ipc/hwcomposer.sock",root)>=(int)sizeof(expected))return ENAMETOOLONG;
 if(strcmp(address.sun_path,expected))return EACCES;
 if(pthread_equal(worker,pthread_self()))return EDEADLK;
 /* shutdown (NOT close) preserves listener ownership for original shared_ptr
  * cleanup and makes the blocked original accept return and its loop exit. */
 if(shutdown(fd,SHUT_RDWR))return errno;
 original_thread_join(server+0x20);
 memcpy(&worker,server+0x20,sizeof(worker));if(worker)return EBUSY;
 fprintf(stderr,"GUEST_REDROID_STREAM_WORKER_JOINED original_join=yes original_thread_exited=yes descriptor_ownership=original caller_must_close_device=yes host_display=no\n");fflush(stderr);return 0;
}

/* Old streaming HAL serializes a fixed 64-byte envelope, while this pinned
 * gralloc's native_handle is 48 bytes (one real FD + eight real integers).
 * Supply an OWNED padded transport buffer, preserving every actual handle
 * byte and FD; do not let the original HAL read beyond a 48-byte allocation.
 * Borrowed original FD must remain live until synchronous original set ends.
 */
int guest_redroid_stream_copy_handle(const void *source,void *destination,size_t capacity){
 const char *enabled=guest_boot_environment("KEAL_VM_REDROID_STREAM_LIFETIME");if(!enabled||strcmp(enabled,"1"))return ENOTSUP;
 if(!source||!destination)return EINVAL;if(capacity!=64)return EMSGSIZE;
 int32_t header[3];memcpy(header,source,sizeof(header));if(header[0]!=12||header[1]!=1||header[2]!=8)return ENOTSUP;
 memmove(destination,source,48);memset((unsigned char*)destination+48,0,16);return 0;
}
