/* Independent C implementation of a deliberately unpublished PARTIAL
 * Composer3 Binder contract backed by unchanged original Redroid HWC2-on-1.
 * Fixed original generated BpComposer/BpComposerClient ELF establishes numeric
 * method IDs/wire order; not inferred from current online interface ordering.
 * No fabricated C++ objects: original allocator + original adapter constructor,
 * and original virtual C HAL dispatch. Unsupported operations never succeed.
 * Contract tests remain separately opt-in. The private experimental service
 * registers a live software backend, without stable-version/hash conformance.
 */
#define _GNU_SOURCE 1
#include "guest_composer_aidl.h"
#include "guest_redroid_stream.h"
#include <android/binder_parcel.h>
#include <android/binder_status.h>
#include <dlfcn.h>
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <link.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/system_properties.h>
#include <poll.h>
#include <unistd.h>
#include <sys/stat.h>
#include <math.h>
#include <sys/ioctl.h>
#include <linux/sync_file.h>
#include <time.h>
#include <dirent.h>
extern const char *guest_boot_environment(const char*);
struct device {uint32_t tag,version;void *module;uint64_t reserved[12];int (*close)(void*);};
struct methods {int (*open)(const void*,const char*,struct device**);};
struct module {uint32_t tag;uint16_t version,hal;const char *id,*name,*author;struct methods *methods;void *dso;uint64_t reserved[25];};
struct composer2 {struct device common;void (*caps)(void*,uint32_t*,int32_t*);void *(*function)(void*,int32_t);};
_Static_assert(sizeof(struct module)==248,"pinned original hardware module");
_Static_assert(sizeof(struct device)==120,"pinned original hardware device");
_Static_assert(sizeof(struct composer2)==136,"pinned original HWC2 dispatch");
#define MAX_LAYERS 128
#define COMPOSER_MAX_TARGET_SLOTS 64u
/* Pinned SurfaceFlinger requests one scratch slot in addition to 64 slots. */
#define COMPOSER_MAX_LAYER_BUFFER_SLOTS 65u
struct native_handle_wire {int32_t version,fds,ints,data[13];};
struct target_slot {struct native_handle_wire wire;int used;};
struct layer {uint64_t id;int used;unsigned slot_count;int active_slot;struct target_slot *buffers;};
struct hwc_region {size_t count;const void *rects;};
_Static_assert(sizeof(struct native_handle_wire)==64,"fixed original stream envelope");
#include "guest_composer_color_attributes.inc"
#include "guest_composer_colors.inc"
#include "guest_composer_cpu_stream.inc"
struct backend {struct cpu_stream stream;struct color_attr_state color_attributes;struct composer_color_source colors;pthread_mutex_t lock;_Atomic unsigned references;struct device *raw;struct composer2 *hwc;AIBinder *callback;struct layer layers[MAX_LAYERS];struct target_slot targets[COMPOSER_MAX_TARGET_SLOTS];unsigned target_bound,slot_count;uint64_t display;uint64_t actual_present_calls,actual_release_query_calls,observed_release_entries,observed_release_fds,observed_present_fds;int32_t vsync_period;unsigned display_target_live,display_target_slot,connected,client_live,client_created,closing,timing_hint_logged;};
static void composer_display_disconnect(void);
static pthread_mutex_t singleton_lock=PTHREAD_MUTEX_INITIALIZER;
static int singleton_live;
static pthread_once_t classes_once=PTHREAD_ONCE_INIT,helpers_once=PTHREAD_ONCE_INIT;
static AIBinder_Class *composer_class,*client_class,*callback_class;
static void *module_handle,*adapter_handle,*cpp_handle;
static struct module *original_module;
static void (*construct_adapter)(void*,void*),(*destroy_adapter)(void*),(*original_delete)(void*);
static void *(*original_new)(size_t);
static int helpers_ready;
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
static int pinned(void *symbol,const unsigned char *id,size_t size){Dl_info info;if(!symbol||!dladdr(symbol,&info))return 0;struct pin p={info.dli_fbase,id,size,0};dl_iterate_phdr(check_pin,&p);return p.matched;}
static void load_helpers(void){
 static const unsigned char adapter_id[]={0x2e,0xb3,0xa4,0x81,0x44,0xad,0xa9,0xe7,0xbd,0xc8,0xd0,0xe2,0x31,0x81,0x1f,0x90};
 static const unsigned char cpp_id[]={0x46,0x68,0x83,0x7a,0x29,0xaf,0xdd,0x9f,0xdb,0xa5,0x31,0xa2,0x39,0xfb,0xfb,0x96,0x52,0x80,0xcc,0x24};
 module_handle=dlopen("/vendor/lib64/hw/hwcomposer.redroid.so",RTLD_NOW|RTLD_LOCAL);
 adapter_handle=dlopen("/vendor/lib64/libhwc2on1adapter.so",RTLD_NOW|RTLD_LOCAL);
 cpp_handle=dlopen("libc++.so",RTLD_NOW|RTLD_LOCAL);
 if(module_handle)original_module=dlsym(module_handle,"HMI");
 if(adapter_handle){construct_adapter=(void*)dlsym(adapter_handle,"_ZN7android14HWC2On1AdapterC1EP21hwc_composer_device_1");destroy_adapter=(void*)dlsym(adapter_handle,"_ZN7android14HWC2On1AdapterD1Ev");}
 if(cpp_handle){original_new=(void*)dlsym(cpp_handle,"_Znwm");original_delete=(void*)dlsym(cpp_handle,"_ZdlPv");}
 helpers_ready=original_module&&guest_redroid_stream_validate_module(original_module)==0&&pinned((void*)construct_adapter,adapter_id,sizeof(adapter_id))&&pinned((void*)destroy_adapter,adapter_id,sizeof(adapter_id))&&pinned((void*)original_new,cpp_id,sizeof(cpp_id))&&pinned((void*)original_delete,cpp_id,sizeof(cpp_id));
}
static binder_status_t status_reply(AParcel *out,int32_t error){
 AStatus *s=error?AStatus_fromServiceSpecificError(error):AStatus_newOk();if(!s)return STATUS_NO_MEMORY;binder_status_t result=AParcel_writeStatusHeader(out,s);AStatus_delete(s);return result;
}
static int end_input(const AParcel *in){return AParcel_getDataPosition(in)==AParcel_getDataSize(in);}
/* The original adapter stores the handle POINTER we hand to setLayerBuffer and
 * only rebuilds its HWC1 layer list on the next prepare, so slot storage must
 * outlive destroyLayer even though the FDs must close immediately. Storage is
 * therefore reused per layer index and freed only once the adapter is gone. */
static void release_layer_slots(struct layer *layer){
 if(layer->buffers)for(unsigned slot=0;slot<COMPOSER_MAX_LAYER_BUFFER_SLOTS;slot++){
  if(layer->buffers[slot].used)close(layer->buffers[slot].wire.data[0]);
  memset(&layer->buffers[slot],0,sizeof(layer->buffers[slot]));
 }
 layer->used=0;layer->id=0;layer->active_slot=-1;
}
static void free_layer_storage(struct layer *layer){release_layer_slots(layer);free(layer->buffers);memset(layer,0,sizeof(*layer));}
static void retain(struct backend *b){unsigned previous=atomic_fetch_add(&b->references,1);if(guest_boot_environment("KEAL_VM_BINDER_TRACE"))fprintf(stderr,"COMPOSER_REF_RETAIN old=%u\n",previous);}
static void release(struct backend *b){
 unsigned previous=atomic_fetch_sub(&b->references,1);if(guest_boot_environment("KEAL_VM_BINDER_TRACE"))fprintf(stderr,"COMPOSER_REF_RELEASE old=%u\n",previous);if(previous!=1)return;
 pthread_mutex_lock(&b->lock);b->closing=1;AIBinder *old=b->callback;b->callback=NULL;pthread_mutex_unlock(&b->lock);
 if(old)AIBinder_decStrong(old);
 /* Last Binder owner closes actual HAL after all worker callbacks have been
  * prevented from taking new Binder refs. No callback holds this lock while
  * transacting. Original close joins VSync as well as prepared accept worker. */
 cpu_stream_stop(&b->stream);
 int result=guest_redroid_stream_prepare_close(b->raw);
 if(result){fprintf(stderr,"GUEST_COMPOSER_BACKEND_CLOSE_FATAL errno=%d no_fake_close=yes\n",result);abort();}
 if(restore_color_attributes(&b->color_attributes)){fprintf(stderr,"GUEST_COMPOSER_COLOR_API_RESTORE_FATAL no_fake_close=yes\n");abort();}
 composer_display_disconnect();
 destroy_adapter(b->hwc);original_delete(b->hwc);
 for(unsigned i=0;i<MAX_LAYERS;i++)free_layer_storage(&b->layers[i]);
 pthread_mutex_destroy(&b->lock);free(b);
 pthread_mutex_lock(&singleton_lock);singleton_live=0;pthread_mutex_unlock(&singleton_lock);
 fprintf(stderr,"GUEST_COMPOSER_BACKEND_CLOSED original_HWC_workers_joined=yes original_C_HAL_API_restored=yes registry=no\n");
}
static void *binder_create(void *argument){struct backend *b=argument;retain(b);return b;}
static void composer_destroy(void *argument){release(argument);}
static void client_destroy(void *argument){
 struct backend *b=argument;if(guest_boot_environment("KEAL_VM_BINDER_TRACE"))fprintf(stderr,"COMPOSER_CLIENT_DESTROY actual=yes\n");pthread_mutex_lock(&b->lock);b->client_live=0;
 /* Stop all future VSync callbacks and retire only actual allocated layers. */
 int (*vsync)(void*,uint64_t,int)=(void*)b->hwc->function(b->hwc,42);if(vsync)vsync(b->hwc,b->display,2);
 int (*destroy)(void*,uint64_t,uint64_t)=(void*)b->hwc->function(b->hwc,4);
 for(unsigned i=0;i<MAX_LAYERS;i++)if(b->layers[i].used){if(destroy&&destroy(b->hwc,b->display,b->layers[i].id)==0)release_layer_slots(&b->layers[i]);}
 for(unsigned i=0;i<COMPOSER_MAX_TARGET_SLOTS;i++)if(b->targets[i].used){close(b->targets[i].wire.data[0]);b->targets[i].used=0;}b->target_bound=0;
 AIBinder *old=b->callback;b->callback=NULL;pthread_mutex_unlock(&b->lock);if(old)AIBinder_decStrong(old);release(b);
}
static binder_status_t unused_callback(AIBinder *binder,transaction_code_t code,const AParcel *in,AParcel *out){(void)binder;(void)code;(void)in;(void)out;return STATUS_UNKNOWN_TRANSACTION;}
static void *unused_create(void *arg){return arg;}
static void unused_destroy(void *arg){(void)arg;}
/* Real callback events only. Hotplug comes from the original adapter's primary
 * display population. VSync timestamp comes from the original HWC1 worker. */
static binder_status_t send_callback(struct backend *b,unsigned code,uint64_t display,int64_t timestamp,int connected){
 pthread_mutex_lock(&b->lock);AIBinder *callback=!b->closing?b->callback:NULL;int32_t period=b->vsync_period;if(callback)AIBinder_incStrong(callback);pthread_mutex_unlock(&b->lock);
 if(!callback)return STATUS_OK;
 AParcel *in=NULL,*out=NULL;binder_status_t result=AIBinder_prepareTransaction(callback,&in);
 if(!result)result=AParcel_writeInt64(in,(int64_t)display);
 if(!result&&code==1)result=AParcel_writeBool(in,connected!=0);
 if(!result&&code==4)result=AParcel_writeInt64(in,timestamp);
 if(!result&&code==4)result=AParcel_writeInt32(in,period);
 /* Original generated callback: hotplug is synchronous, refresh/VSync are
  * oneway. Never read a nonexistent status header from a void reply. */
 if(!result)result=AIBinder_transact(callback,code,&in,&out,code==1?0:FLAG_ONEWAY);
 if(!result&&code==1){AStatus *status=NULL;result=AParcel_readStatusHeader(out,&status);if(!result&&!AStatus_isOk(status))result=STATUS_FAILED_TRANSACTION;if(status)AStatus_delete(status);}
 if(in)AParcel_delete(in);if(out)AParcel_delete(out);AIBinder_decStrong(callback);return result;
}
static void on_hotplug(void *data,uint64_t display,int32_t connected){struct backend *b=data;pthread_mutex_lock(&b->lock);b->display=display;b->connected=connected==1;pthread_mutex_unlock(&b->lock);}
static void on_vsync(void *data,uint64_t display,int64_t timestamp){binder_status_t status=send_callback(data,4,display,timestamp,0);if(status)fprintf(stderr,"GUEST_COMPOSER_CALLBACK_ERROR event=vsync status=%d\n",status);}
static void on_refresh(void *data,uint64_t display){(void)send_callback(data,2,display,0,0);}
static binder_status_t composer_transact(AIBinder *binder,transaction_code_t code,const AParcel *in,AParcel *out){
 struct backend *b=AIBinder_getUserData(binder);if(!b)return STATUS_BAD_VALUE;
 if(guest_boot_environment("KEAL_VM_COMPOSER_SERVICE_EXPERIMENT")){fprintf(stderr,"GUEST_COMPOSER_SERVICE_TX code=%u\n",code);fflush(stderr);}
 if(!end_input(in))return STATUS_BAD_VALUE;
 if(code==1){
  pthread_mutex_lock(&b->lock);if(b->client_created){pthread_mutex_unlock(&b->lock);return status_reply(out,6);}b->client_live=1;b->client_created=1;pthread_mutex_unlock(&b->lock);
  AIBinder *client=AIBinder_new(client_class,b);if(!client){pthread_mutex_lock(&b->lock);b->client_live=0;b->client_created=0;pthread_mutex_unlock(&b->lock);return STATUS_NO_MEMORY;}
  binder_status_t result=status_reply(out,0);if(!result)result=AParcel_writeStrongBinder(out,client);AIBinder_decStrong(client);return result;
 }
 if(code==2){
  int32_t caps[64];uint32_t count=0;pthread_mutex_lock(&b->lock);b->hwc->caps(b->hwc,&count,NULL);
  if(count>64){pthread_mutex_unlock(&b->lock);return status_reply(out,6);}uint32_t actual=count;b->hwc->caps(b->hwc,&actual,caps);pthread_mutex_unlock(&b->lock);if(actual>count)return status_reply(out,6);
  /* HWC2 has1/2/3 identical AIDL sideband/skip-transform/present-fence meanings.
   * Never copy unknown enum domains into a fabricated capability vector. */
  for(uint32_t i=0;i<actual;i++)if(caps[i]<1||caps[i]>3)return status_reply(out,8);
  binder_status_t result=status_reply(out,0);return result?result:AParcel_writeInt32Array(out,caps,(int32_t)actual);
 }
 /* Deliberately NOT version/hash compatible yet: no stable API claim. */
 if(code==16777215u||code==16777214u)return STATUS_UNKNOWN_TRANSACTION;
 return status_reply(out,8);
}
static binder_status_t vector_query(struct backend *b,int descriptor,const AParcel *in,AParcel *out){
 int64_t display;if(AParcel_readInt64(in,&display)||!end_input(in))return STATUS_BAD_VALUE;
 int (*fn)(void*,uint64_t,uint32_t*,int32_t*)=(void*)b->hwc->function(b->hwc,descriptor);if(!fn)return status_reply(out,8);
 uint32_t count=0;int error=fn(b->hwc,(uint64_t)display,&count,NULL);if(error)return status_reply(out,error);if(count>64)return status_reply(out,6);int32_t data[64];uint32_t actual=count;error=fn(b->hwc,(uint64_t)display,&actual,data);if(error)return status_reply(out,error);if(actual>count)return status_reply(out,6);
 binder_status_t result=status_reply(out,0);return result?result:AParcel_writeInt32Array(out,data,(int32_t)actual);
}
#include "guest_composer_display.inc"
#include "guest_composer_commands.inc"
#include "guest_composer_colors_codec.inc"
static binder_status_t client_transact_locked(struct backend *b,transaction_code_t code,const AParcel *in,AParcel *out){
 if(guest_boot_environment("KEAL_VM_COMPOSER_SERVICE_EXPERIMENT")){fprintf(stderr,"GUEST_COMPOSER_SERVICE_CLIENT_TX code=%u bytes=%d\n",code,AParcel_getDataSize(in));fflush(stderr);}
 int64_t display,layer;int32_t value,config,attribute;int error;bool enabled;
 switch(code){
 case 5:return execute_commands(b,in,out);
 case 1:{
  int32_t slots;if(AParcel_readInt64(in,&display)||AParcel_readInt32(in,&slots)||!end_input(in))return STATUS_BAD_VALUE;if(slots<1||(unsigned)slots>COMPOSER_MAX_LAYER_BUFFER_SLOTS)return status_reply(out,4);
  unsigned slot=MAX_LAYERS;for(unsigned i=0;i<MAX_LAYERS;i++)if(!b->layers[i].used){slot=i;break;}if(slot==MAX_LAYERS)return status_reply(out,6);
  int (*create)(void*,uint64_t,uint64_t*)=(void*)b->hwc->function(b->hwc,2);if(!create)return status_reply(out,8);
  struct target_slot *buffers=b->layers[slot].buffers;
  if(!buffers){buffers=calloc(COMPOSER_MAX_LAYER_BUFFER_SLOTS,sizeof(*buffers));if(!buffers)return status_reply(out,6);b->layers[slot].buffers=buffers;}
  uint64_t id=0;error=create(b->hwc,(uint64_t)display,&id);if(error)return status_reply(out,error);
  release_layer_slots(&b->layers[slot]);
  b->layers[slot].id=id;b->layers[slot].used=1;b->layers[slot].slot_count=(unsigned)slots;b->layers[slot].active_slot=-1;binder_status_t result=status_reply(out,0);if(!result)result=AParcel_writeInt64(out,(int64_t)id);return result;
 }
 case 3:{
  if(AParcel_readInt64(in,&display)||AParcel_readInt64(in,&layer)||!end_input(in))return STATUS_BAD_VALUE;int (*destroy)(void*,uint64_t,uint64_t)=(void*)b->hwc->function(b->hwc,4);if(!destroy)return status_reply(out,8);error=destroy(b->hwc,(uint64_t)display,(uint64_t)layer);if(!error)for(unsigned i=0;i<MAX_LAYERS;i++)if(b->layers[i].used&&b->layers[i].id==(uint64_t)layer)release_layer_slots(&b->layers[i]);return status_reply(out,error);
 }
 case 6:{
  if(AParcel_readInt64(in,&display)||!end_input(in))return STATUS_BAD_VALUE;int (*fn)(void*,uint64_t,uint32_t*)=(void*)b->hwc->function(b->hwc,7);if(!fn)return status_reply(out,8);uint32_t active=0;error=fn(b->hwc,(uint64_t)display,&active);binder_status_t result=status_reply(out,error);return result||error?result:AParcel_writeInt32(out,(int32_t)active);
 }
 case 7:case 19:case 24:case 35:return color_dispatch(b,code,in,out);
 /* The pinned HWC1 software output implements no optional per-display
  * capabilities, HDR metadata keys or content-type switching. A supported
  * enumeration with zero entries does not enable any corresponding setter.
  * Verify that the original backend still has this actual active display. */
 case 10:case 21:case 25:{
  if(AParcel_readInt64(in,&display)||!end_input(in))return STATUS_BAD_VALUE;
  if(!b->connected||(uint64_t)display!=b->display)return status_reply(out,2);
  int (*active)(void*,uint64_t,uint32_t*)=(void*)b->hwc->function(b->hwc,7);
  if(!active)return status_reply(out,8);
  uint32_t id=0;error=active(b->hwc,(uint64_t)display,&id);
  if(error)return status_reply(out,color_hal_error(error));
  binder_status_t result=status_reply(out,0);
  return result?result:AParcel_writeInt32Array(out,NULL,0);
 }
 case 11:return vector_query(b,12,in,out);
 case 9:{
  if(AParcel_readInt64(in,&display)||AParcel_readInt32(in,&config)||AParcel_readInt32(in,&attribute)||!end_input(in))return STATUS_BAD_VALUE;
  int (*fn)(void*,uint64_t,uint32_t,int32_t,int32_t*)=(void*)b->hwc->function(b->hwc,11);if(!fn)return status_reply(out,8);error=fn(b->hwc,(uint64_t)display,(uint32_t)config,attribute,&value);binder_status_t result=status_reply(out,error);return result||error?result:AParcel_writeInt32(out,value);
 }
 case 14:{
  if(AParcel_readInt64(in,&display)||!end_input(in))return STATUS_BAD_VALUE;int (*fn)(void*,uint64_t,uint32_t*,char*)=(void*)b->hwc->function(b->hwc,13);if(!fn)return status_reply(out,8);
  uint32_t size=0;error=fn(b->hwc,(uint64_t)display,&size,NULL);if(error)return status_reply(out,error);if(size>255)return status_reply(out,6);char name[256]={0};uint32_t actual=size;error=fn(b->hwc,(uint64_t)display,&actual,name);if(error)return status_reply(out,error);if(actual>size)return status_reply(out,6);binder_status_t result=status_reply(out,0);return result?result:AParcel_writeString(out,name,(int32_t)strnlen(name,actual));
 }
 case 15:{
  if(AParcel_readInt64(in,&display)||!end_input(in))return STATUS_BAD_VALUE;int (*active)(void*,uint64_t,uint32_t*)=(void*)b->hwc->function(b->hwc,7);int (*get)(void*,uint64_t,uint32_t,int32_t,int32_t*)=(void*)b->hwc->function(b->hwc,11);if(!active||!get)return status_reply(out,8);uint32_t id=0;error=active(b->hwc,(uint64_t)display,&id);if(!error)error=get(b->hwc,(uint64_t)display,id,3,&value);binder_status_t result=status_reply(out,error);return result||error?result:AParcel_writeInt32(out,value);
 }
 case 20:{if(!end_input(in))return STATUS_BAD_VALUE;uint32_t (*fn)(void*)=(void*)b->hwc->function(b->hwc,18);if(!fn)return status_reply(out,8);uint32_t count=fn(b->hwc);binder_status_t result=status_reply(out,0);return result?result:AParcel_writeInt32(out,(int32_t)count);}
 case 34:{
  if(AParcel_readInt64(in,&display)||AParcel_readInt32(in,&value)||!end_input(in))return STATUS_BAD_VALUE;
  if((uint64_t)display!=b->display)return status_reply(out,2);if(value<1||(unsigned)value>COMPOSER_MAX_TARGET_SLOTS)return status_reply(out,4);
  for(unsigned i=(unsigned)value;i<COMPOSER_MAX_TARGET_SLOTS;i++)if(b->targets[i].used)return status_reply(out,6);b->slot_count=(unsigned)value;return status_reply(out,0);
 }
 case 28:case 38:{
  if(AParcel_readInt64(in,&display)||AParcel_readInt32(in,&value)||!end_input(in))return STATUS_BAD_VALUE;
  int (*fn)(void*,uint64_t,int32_t)=(void*)b->hwc->function(b->hwc,code==28?22:41);if(!fn)return status_reply(out,8);return status_reply(out,fn(b->hwc,(uint64_t)display,value));
 }
 case 40:{
  if(AParcel_readInt64(in,&display)||AParcel_readBool(in,&enabled)||!end_input(in))return STATUS_BAD_VALUE;int (*fn)(void*,uint64_t,int32_t)=(void*)b->hwc->function(b->hwc,42);if(!fn)return status_reply(out,8);return status_reply(out,fn(b->hwc,(uint64_t)display,enabled?1:2));
 }
 case 16777215u:case 16777214u:return STATUS_UNKNOWN_TRANSACTION;
 default:return status_reply(out,8);
 }
}
static binder_status_t client_transact(AIBinder *binder,transaction_code_t code,const AParcel *in,AParcel *out){
 struct backend *b=AIBinder_getUserData(binder);if(!b)return STATUS_BAD_VALUE;
 if(code==27){
  AIBinder *new_callback=NULL;if(AParcel_readStrongBinder(in,&new_callback)||!end_input(in)){if(new_callback)AIBinder_decStrong(new_callback);return STATUS_BAD_VALUE;}
  if(!new_callback)return status_reply(out,4);
  if(!AIBinder_associateClass(new_callback,callback_class)){
   const AIBinder_Class *klass=AIBinder_getClass(new_callback);const char *name=klass?AIBinder_Class_getDescriptor(klass):NULL;
   if(!name||strcmp(name,"android.hardware.graphics.composer3.IComposerCallback")){AIBinder_decStrong(new_callback);return status_reply(out,4);}
  }
  pthread_mutex_lock(&b->lock);AIBinder *old=b->callback;b->callback=new_callback;uint64_t display=b->display;unsigned connected=b->connected;pthread_mutex_unlock(&b->lock);if(old)AIBinder_decStrong(old);
  binder_status_t callback_result=send_callback(b,1,display,0,(int)connected);if(callback_result)return callback_result;return status_reply(out,0);
 }
 pthread_mutex_lock(&b->lock);binder_status_t result=client_transact_locked(b,code,in,out);pthread_mutex_unlock(&b->lock);return result;
}
static binder_status_t backend_dump(AIBinder *binder,int fd,const char **args,uint32_t count){
 (void)args;if(count)return STATUS_BAD_VALUE;struct backend *b=AIBinder_getUserData(binder);if(!b||fd<0)return STATUS_BAD_VALUE;
 pthread_mutex_lock(&b->lock);void (*dump)(void*,uint32_t*,char*)=(void*)b->hwc->function(b->hwc,6);if(!dump){pthread_mutex_unlock(&b->lock);return STATUS_UNKNOWN_TRANSACTION;}
 uint32_t bytes=0;dump(b->hwc,&bytes,NULL);if(bytes>256*1024){pthread_mutex_unlock(&b->lock);return STATUS_NO_MEMORY;}
 char *text=calloc((size_t)bytes+1,1);if(!text){pthread_mutex_unlock(&b->lock);return STATUS_NO_MEMORY;}uint32_t actual=bytes;dump(b->hwc,&actual,text);if(actual>bytes){free(text);pthread_mutex_unlock(&b->lock);return STATUS_BAD_VALUE;}
 binder_status_t status=0;size_t position=0;while(position<actual){ssize_t written=write(fd,text+position,actual-position);if(written<0&&errno==EINTR)continue;if(written<=0){status=STATUS_FAILED_TRANSACTION;break;}position+=(size_t)written;}free(text);
 for(unsigned i=0;i<MAX_LAYERS&&!status;i++)if(b->layers[i].used){struct layer *l=&b->layers[i];
  for(unsigned j=0;j<l->slot_count;j++)if(l->buffers[j].used){struct target_slot *s=&l->buffers[j];struct stat backing;if(fstat(s->wire.data[0],&backing)){status=STATUS_FAILED_TRANSACTION;break;}
   if(dprintf(fd,"KEAL_VM_LAYER_BUFFER layer=%llu slot=%u active=%d handle=%p fd=%d dev=%llu inode=%llu bytes=%lld\n",(unsigned long long)l->id,j,l->active_slot== (int)j,(void*)&s->wire,s->wire.data[0],(unsigned long long)backing.st_dev,(unsigned long long)backing.st_ino,(long long)backing.st_size)<0){status=STATUS_FAILED_TRANSACTION;break;}
  }
 }
 if(!status&&dprintf(fd,"KEAL_VM_COMPOSER_PRESENT_RESULTS actual_present_calls=%llu actual_release_query_calls=%llu observed_release_entries=%llu observed_release_FDs=%llu observed_present_FDs=%llu\n",(unsigned long long)b->actual_present_calls,(unsigned long long)b->actual_release_query_calls,(unsigned long long)b->observed_release_entries,(unsigned long long)b->observed_release_fds,(unsigned long long)b->observed_present_fds)<0)status=STATUS_FAILED_TRANSACTION;
 if(!status&&dprintf(fd,"KEAL_VM_COMPOSER_COLOR_RESULTS software_native_passthrough_defaults=%llu actual_attribute_calls=%llu actual_color_queries=%llu actual_HDR_queries=%llu actual_setColorMode_calls=%llu\n",(unsigned long long)atomic_load(&b->color_attributes.native_passthrough_defaults),(unsigned long long)atomic_load(&b->color_attributes.calls),(unsigned long long)b->colors.color_query_calls,(unsigned long long)b->colors.hdr_query_calls,(unsigned long long)b->colors.set_color_calls)<0)status=STATUS_FAILED_TRANSACTION;
 /* Diagnostic observation of this process's actual descriptors, including the
  * dump transport FD but excluding the temporary proc directory iterator. */
 if(!status){DIR *dir=opendir("/proc/self/fd");if(!dir)status=STATUS_FAILED_TRANSACTION;else{
  unsigned descriptors=0;struct dirent *entry;while((entry=readdir(dir)))if(strcmp(entry->d_name,".")&&strcmp(entry->d_name,".."))descriptors++;
  closedir(dir);if(!descriptors||dprintf(fd,"KEAL_VM_COMPOSER_BACKEND_FDS open=%u\n",descriptors-1)<0)status=STATUS_FAILED_TRANSACTION;
 }}
 pthread_mutex_unlock(&b->lock);return status;
}
static void create_classes(void){
 composer_class=AIBinder_Class_define("android.hardware.graphics.composer3.IComposer",binder_create,composer_destroy,composer_transact);
 client_class=AIBinder_Class_define("android.hardware.graphics.composer3.IComposerClient",binder_create,client_destroy,client_transact);
 AIBinder_Class_setOnDump(composer_class,backend_dump);AIBinder_Class_setOnDump(client_class,backend_dump);
 callback_class=AIBinder_Class_define("android.hardware.graphics.composer3.IComposerCallback",unused_create,unused_destroy,unused_callback);
}
AIBinder *guest_composer_aidl_create_for_test(void){
 const char *enabled=guest_boot_environment("KEAL_VM_COMPOSER_INTERFACE_TEST"),*service=guest_boot_environment("KEAL_VM_COMPOSER_SERVICE_EXPERIMENT");if((!enabled||strcmp(enabled,"1"))&&(!service||strcmp(service,"1"))){errno=ENOTSUP;return NULL;}
 const char *lifetime=guest_boot_environment("KEAL_VM_REDROID_STREAM_LIFETIME"),*graphics=guest_boot_environment("KEAL_VM_GRAPHICS_PASSTHROUGH");
 if(!lifetime||strcmp(lifetime,"1")||!graphics||strcmp(graphics,"1")){errno=ENOTSUP;return NULL;}
 char gralloc[PROP_VALUE_MAX];if(__system_property_get("ro.hardware.gralloc",gralloc)<=0||strcmp(gralloc,"redroid")){errno=ENOTSUP;return NULL;}
 pthread_mutex_lock(&singleton_lock);if(singleton_live){pthread_mutex_unlock(&singleton_lock);errno=EBUSY;return NULL;}singleton_live=1;pthread_mutex_unlock(&singleton_lock);
 pthread_once(&helpers_once,load_helpers);pthread_once(&classes_once,create_classes);
 if(!helpers_ready||!composer_class||!client_class||!callback_class){errno=ENOTSUP;goto fail;}
 struct backend *b=calloc(1,sizeof(*b));if(!b){errno=ENOMEM;goto fail;}pthread_mutex_init(&b->lock,NULL);atomic_init(&b->references,1);
 b->stream.fd=-1;
 const char *profile=guest_boot_environment("KEAL_VM_DISPLAY_PROFILE");
 int use_stream=service&&!strcmp(service,"1")&&profile&&!strcmp(profile,CPU_STREAM_PROFILE);
 if(use_stream){
  char streaming[PROP_VALUE_MAX];
  const char *sink=guest_boot_environment("KEAL_VM_DISPLAY_SOCKET"),*token=guest_boot_environment("KEAL_VM_DISPLAY_TOKEN");
  if(!sink||!*sink||strlen(sink)>100||!token||strlen(token)!=32||
     __system_property_get("ro.boot.use_redroid_stream",streaming)!=1||strcmp(streaming,"1")){
   pthread_mutex_destroy(&b->lock);free(b);errno=EINVAL;goto fail;
  }
  int failure=cpu_stream_parent();
  if(failure){fprintf(stderr,"GUEST_COMPOSER_CPU_STREAM_PARENT_FAILED errno=%d\n",failure);pthread_mutex_destroy(&b->lock);free(b);errno=failure;goto fail;}
 }
 int status=original_module->methods->open(original_module,"composer",&b->raw);if(status||!b->raw){errno=ENODEV;pthread_mutex_destroy(&b->lock);free(b);goto fail;}
 status=install_color_attributes(&b->color_attributes,b->raw,original_module);
 if(status){int cleanup=guest_redroid_stream_prepare_close(b->raw);if(cleanup)abort();b->raw->close(b->raw);pthread_mutex_destroy(&b->lock);free(b);errno=status;goto fail;}
 b->slot_count=COMPOSER_MAX_TARGET_SLOTS;b->hwc=original_new(0x228);construct_adapter(b->hwc,b->raw);
 int (*register_callback)(void*,int32_t,void*,void(*)(void))=(void*)b->hwc->function(b->hwc,21);
 if(!register_callback||register_callback(b->hwc,1,b,(void(*)(void))on_hotplug)||!b->connected||register_callback(b->hwc,2,b,(void(*)(void))on_refresh)||register_callback(b->hwc,3,b,(void(*)(void))on_vsync)){errno=ENODEV;release(b);return NULL;}
 int (*active)(void*,uint64_t,uint32_t*)=(void*)b->hwc->function(b->hwc,7);int (*get)(void*,uint64_t,uint32_t,int32_t,int32_t*)=(void*)b->hwc->function(b->hwc,11);uint32_t id=0;
 if(!active||!get||active(b->hwc,b->display,&id)||get(b->hwc,b->display,id,3,&b->vsync_period)||b->vsync_period<=0){errno=ENODEV;release(b);return NULL;}
 if(use_stream){
  int failure=cpu_stream_start(&b->stream,original_module);
  if(failure){fprintf(stderr,"GUEST_COMPOSER_CPU_STREAM_FAILED errno=%d\n",failure);release(b);errno=failure;return NULL;}
 }
 b->colors=(struct composer_color_source){.device=b->hwc,.function=b->hwc->function,.display=b->display};
 AIBinder *result=AIBinder_new(composer_class,b);release(b);if(!result)errno=ENOMEM;return result;
fail:
 pthread_mutex_lock(&singleton_lock);singleton_live=0;pthread_mutex_unlock(&singleton_lock);return NULL;
}
