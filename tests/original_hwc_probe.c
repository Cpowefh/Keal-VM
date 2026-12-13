/* C hardware module ABI probe. Only original hardware objects, no HIDL service.
 * ABI declarations below are minimal public hardware HAL function layouts,
 * verified against the pinned original service's HwcHalImpl dispatch disassembly.
 * No implementation copied from any other project. */
#define _GNU_SOURCE 1
#include <assert.h>
#include <dlfcn.h>
#include <inttypes.h>
#include <elf.h>
#include <link.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
struct module;struct device;
struct methods {int (*open)(const struct module*,const char*,struct device**);};
struct module {uint32_t tag;uint16_t version,hal;const char *id,*name,*author;struct methods *methods;void *dso;uint64_t reserved[25];};
struct device {uint32_t tag,version;struct module *module;uint64_t reserved[12];int (*close)(struct device*);};
struct composer {struct device common;void (*capabilities)(struct composer*,uint32_t*,int32_t*);void (*function)(void);};
_Static_assert(sizeof(struct module)==248,"arm64 hardware module layout");
_Static_assert(sizeof(struct device)==120,"arm64 hardware device layout");
_Static_assert(offsetof(struct composer,function)==128,"arm64 HWC2 dispatch offset");
struct procs {void (*invalidate)(const struct procs*);void (*vsync)(const struct procs*,int,int64_t);void (*hotplug)(const struct procs*,int,int);};
struct composer1 {struct device common;int (*prepare)(void*,size_t,void**);int (*set)(void*,size_t,void**);int (*event)(void*,int,int,int);int (*power)(void*,int,int);int (*query)(void*,int,int*);void (*register_procs)(void*,const struct procs*);void (*dump)(void*,char*,int);int (*configs)(void*,int,uint32_t*,size_t*);int (*attributes)(void*,int,uint32_t,const uint32_t*,int32_t*);};
_Static_assert(offsetof(struct composer1,event)==136,"HWC1 eventControl original offset");
_Static_assert(offsetof(struct composer1,register_procs)==160,"HWC1 registerProcs original offset");
static struct device *raw_device;
static void (*adapter_destructor)(void*);static void (*original_delete)(void*);
static int close_original_device(struct device *device){if(getenv("KEAL_VM_REDROID_STREAM_LIFETIME")){int (*prepare)(void*)=(void*)dlsym(RTLD_DEFAULT,"guest_redroid_stream_prepare_close");assert(prepare);int status=prepare(raw_device);printf("ORIGINAL_HWC_PREPARE_CLOSE result=%d\n",status);assert(status==0);}if(adapter_destructor){adapter_destructor(device);original_delete(device);return 0;}return device->close(device);}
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


static pthread_mutex_t mutex=PTHREAD_MUTEX_INITIALIZER;static pthread_cond_t cond=PTHREAD_COND_INITIALIZER;static uint64_t display;static unsigned connected,vsyncs;
static void hotplug(void *data,uint64_t id,int32_t state){(void)data;pthread_mutex_lock(&mutex);if(state==1){display=id;connected++;}pthread_cond_signal(&cond);pthread_mutex_unlock(&mutex);fprintf(stderr,"ORIGINAL_HWC_HOTPLUG display=%"PRIu64" connected=%d\n",id,state);}
static void vsync(void *data,uint64_t id,int64_t timestamp){(void)data;(void)id;(void)timestamp;pthread_mutex_lock(&mutex);vsyncs++;pthread_cond_signal(&cond);pthread_mutex_unlock(&mutex);}
static void refresh(void *data,uint64_t id){(void)data;(void)id;}
static void hwc1_vsync(const struct procs *p,int display_id,int64_t timestamp){(void)p;vsync(NULL,(uint64_t)display_id,timestamp);}
static void hwc1_invalidate(const struct procs *p){(void)p;}
static void hwc1_hotplug(const struct procs *p,int id,int state){(void)p;hotplug(NULL,(uint64_t)id,state);}
static int probe_hwc1(struct device *device){
 struct composer1 *hwc=(void*)device;printf("ORIGINAL_HWC_DEVICE version=0x%x ABI=HWC1\n",device->version);
 assert(hwc->configs&&hwc->attributes&&hwc->register_procs&&hwc->event);
 size_t count=4;uint32_t configs[4];assert(hwc->configs(hwc,0,configs,&count)==0&&count>0&&count<=4);
 const uint32_t attributes[]={2,3,1,0};int32_t values[3]={0};assert(hwc->attributes(hwc,0,configs[0],attributes,values)==0);
 assert(values[0]==64&&values[1]==64&&values[2]>0);printf("ORIGINAL_HWC1_DISPLAY width=%d height=%d period_ns=%d configs=%zu\n",values[0],values[1],values[2],count);
 static const struct procs callbacks={hwc1_invalidate,hwc1_vsync,hwc1_hotplug};hwc->register_procs(hwc,&callbacks);assert(hwc->event(hwc,0,0,1)==0);
 pthread_mutex_lock(&mutex);struct timespec deadline;clock_gettime(CLOCK_REALTIME,&deadline);deadline.tv_sec+=2;while(vsyncs<2){if(pthread_cond_timedwait(&cond,&mutex,&deadline))break;}unsigned observed=vsyncs;pthread_mutex_unlock(&mutex);assert(hwc->event(hwc,0,0,0)==0);
 if(observed<2){fprintf(stderr,"ORIGINAL_HWC1_NO_REAL_VSYNC\n");return 6;}
 printf("ORIGINAL_HWC_QUERY_VSYNC_OK ABI=HWC1 real_vsyncs=%u HIDL_service_registered=no frame_presented=no host_display=no desktop_verified=no\n",observed);
 int result=close_original_device(device);printf("ORIGINAL_HWC_CLOSE result=%d\n",result);return result?7:0;
}
int main(int argc,char **argv){
 int adapter=argc>1&&(!strcmp(argv[1],"adapter")||!strcmp(argv[1],"adapter-colors"));
 setvbuf(stdout,NULL,_IONBF,0);
 void *lib=dlopen("/vendor/lib64/hw/hwcomposer.redroid.so",RTLD_NOW|RTLD_LOCAL);if(!lib){fprintf(stderr,"ORIGINAL_HWC_DLOPEN_FAILED %s\n",dlerror());return 2;}
 struct module *module=dlsym(lib,"HMI");assert(module&&module->methods&&module->methods->open);printf("ORIGINAL_HWC_MODULE id=%s name=%s\n",module->id,module->name);
 struct device *device=NULL;int result=module->methods->open(module,"composer",&device);printf("ORIGINAL_HWC_OPEN result=%d\n",result);if(result||!device)return 3;raw_device=device;
 if(adapter){struct composer1 *one=(void*)device;uint32_t attributes[]={6,0};int32_t values[]={12345};Dl_info method,module_info;assert(dladdr((void*)one->attributes,&method)&&dladdr(module,&module_info)&&method.dli_fbase==module_info.dli_fbase);int attribute_error=one->attributes(one,0,0,attributes,values);printf("ORIGINAL_HWC_RAW_COLOR_ATTRIBUTE version=0x%x function_offset=0x%lx call_result=%d value=%d unchanged_raw_method=yes\n",device->version,(unsigned long)((uintptr_t)one->attributes-(uintptr_t)method.dli_fbase),attribute_error,values[0]);}

 if(adapter){
  void *bridge=dlopen("libhwc2on1adapter.so",RTLD_NOW|RTLD_LOCAL);assert(bridge);
  void (*construct)(void*,void*)=(void*)dlsym(bridge,"_ZN7android14HWC2On1AdapterC1EP21hwc_composer_device_1");
  adapter_destructor=(void*)dlsym(bridge,"_ZN7android14HWC2On1AdapterD1Ev");
  static const unsigned char expected_id[]={0x2e,0xb3,0xa4,0x81,0x44,0xad,0xa9,0xe7,0xbd,0xc8,0xd0,0xe2,0x31,0x81,0x1f,0x90};
  assert(pinned((void*)construct,expected_id,sizeof(expected_id))&&pinned((void*)adapter_destructor,expected_id,sizeof(expected_id)));
  void *cpp=dlopen("libc++.so",RTLD_NOW|RTLD_LOCAL);assert(cpp);void *(*original_new)(size_t)=(void*)dlsym(cpp,"_Znwm");original_delete=(void*)dlsym(cpp,"_ZdlPv");assert(original_new&&original_delete);
  /* Exactly the allocation and ORIGINAL constructor used in the unchanged
   * composer service at ELF+0x83d4. No hand-built object, field or vtable. */
  void *storage=original_new(0x228);construct(storage,device);device=storage;
  puts("ORIGINAL_HWC2_ON1_ADAPTER_CONSTRUCTED original_constructor=yes pinned_build_id=2eb3a48144ada9e7bdc8d0e231811f90");
 }else if(device->version<0x02000000)return probe_hwc1(device);
 struct composer *composer=(void*)device;void *(*get)(struct composer*,int32_t)=(void *(*)(struct composer*,int32_t))composer->function;
 printf("ORIGINAL_HWC_DEVICE ABI=%s\n",adapter?"original-HWC2On1Adapter":"HWC2");
 int32_t (*register_callback)(struct composer*,int32_t,void*,void(*)(void))=(void*)get(composer,21);assert(register_callback);
 assert(register_callback(composer,1,NULL,(void(*)(void))hotplug)==0);assert(register_callback(composer,2,NULL,(void(*)(void))refresh)==0);assert(register_callback(composer,3,NULL,(void(*)(void))vsync)==0);
 pthread_mutex_lock(&mutex);struct timespec deadline;clock_gettime(CLOCK_REALTIME,&deadline);deadline.tv_sec+=3;while(!connected){if(pthread_cond_timedwait(&cond,&mutex,&deadline))break;}pthread_mutex_unlock(&mutex);if(!connected){fprintf(stderr,"ORIGINAL_HWC_NO_DISPLAY_CALLBACK\n");return 4;}
 int32_t (*get_configs)(struct composer*,uint64_t,uint32_t*,uint32_t*)=(void*)get(composer,12);int32_t (*get_attribute)(struct composer*,uint64_t,uint32_t,int32_t,int32_t*)=(void*)get(composer,11);assert(get_configs&&get_attribute);
 uint32_t count=0;assert(get_configs(composer,display,&count,NULL)==0&&count>0&&count<64);uint32_t configs[64];assert(get_configs(composer,display,&count,configs)==0);int32_t width=0,height=0,period=0;assert(get_attribute(composer,display,configs[0],1,&width)==0);assert(get_attribute(composer,display,configs[0],2,&height)==0);assert(get_attribute(composer,display,configs[0],3,&period)==0);assert(width>0&&height>0&&period>0);
 printf("ORIGINAL_HWC_DISPLAY width=%d height=%d period_ns=%d configs=%u\n",width,height,period,count);
 if(adapter){
  int (*colors)(void*,uint64_t,uint32_t*,int32_t*)=(void*)get(composer,10);int (*hdr)(void*,uint64_t,uint32_t*,int32_t*,float*,float*,float*)=(void*)get(composer,17);int (*set_color)(void*,uint64_t,int32_t)=(void*)get(composer,24);assert(colors&&hdr&&set_color);
  uint32_t modes_count=0;assert(colors(composer,display,&modes_count,NULL)==0&&modes_count>0&&modes_count<=64);int32_t modes[64];uint32_t actual=modes_count;assert(colors(composer,display,&actual,modes)==0&&actual==modes_count);
  printf("ORIGINAL_HWC_COLOR_MODES count=%u values=",actual);for(unsigned i=0;i<actual;i++){printf("%s%d",i?",":"",modes[i]);if(modes[i]>=0&&modes[i]<=12)assert(set_color(composer,display,modes[i])==0);}puts("");
  uint32_t hdr_count=0;float max=0,average=0,min=0;assert(hdr(composer,display,&hdr_count,NULL,&max,&average,&min)==0&&hdr_count<=64);int32_t hdr_types[64];uint32_t hdr_actual=hdr_count;assert(hdr(composer,display,&hdr_actual,hdr_types,&max,&average,&min)==0&&hdr_actual==hdr_count);
  printf("ORIGINAL_HWC_COLOR_HDR_REFERENCE_OK real_original_dispatch=yes color_modes=%u reported_color_modes_not_interpreted_as_capabilities=%u HDR_types=%u max=%g average=%g min=%g hardware_color_pipeline_claim=no desktop_verified=no\n",actual,actual,hdr_actual,max,average,min);
 }
 int32_t (*set_vsync)(struct composer*,uint64_t,int32_t)=(void*)get(composer,42);assert(set_vsync);result=set_vsync(composer,display,1);printf("ORIGINAL_HWC_SET_VSYNC result=%d\n",result);if(result)return 5;
 pthread_mutex_lock(&mutex);clock_gettime(CLOCK_REALTIME,&deadline);deadline.tv_sec+=2;while(vsyncs<2){if(pthread_cond_timedwait(&cond,&mutex,&deadline))break;}unsigned observed=vsyncs;pthread_mutex_unlock(&mutex);assert(set_vsync(composer,display,2)==0);
 if(observed<2){fprintf(stderr,"ORIGINAL_HWC_NO_REAL_VSYNC\n");return 6;}
 printf("ORIGINAL_HWC_QUERY_VSYNC_OK hotplug=%u real_vsyncs=%u HIDL_service_registered=no frame_presented=no host_display=no desktop_verified=no\n",connected,observed);
 /* Original close must actually terminate its own worker threads; timeout by
  * outer owned process group is a failure, not a reason to fake successful close. */
 result=close_original_device(device);printf("ORIGINAL_HWC_CLOSE result=%d\n",result);return result?7:0;
}
