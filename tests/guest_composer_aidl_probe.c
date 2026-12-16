/* Original generated Composer3 Bp proxy (not a synthetic C++ object) calls
 * independent unpublished NDK Binder -> actual original HWC2 backend.
 * Does not hook ServiceManager or run SurfaceFlinger against a partial service.
 */
#define _GNU_SOURCE 1
#include <android/binder_ibinder.h>
#include <android/binder_parcel.h>
#include <android/binder_status.h>
#include <assert.h>
#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <dirent.h>
#include <link.h>
#include "guest_composer_aidl.h"
#include "guest_composer_remote_fixture.h"
/* All C++ object instances and shared ownership below are constructed by the
 * unchanged ORIGINAL exported factories. Return slots only hold their actual
 * nontrivial returned value; x8 ABI matches pinned ARM64 original caller. */
struct shared {void *object,*control;};
extern void call_cpp_return(void *fn,void *out,void *argument0,uintptr_t argument1,uintptr_t argument2,uintptr_t argument3,uintptr_t argument4);
__asm__(".text\n.p2align 2\n.global call_cpp_return\n.type call_cpp_return,%function\ncall_cpp_return:\nbti c\nmov x16,x0\nmov x8,x1\nmov x0,x2\nmov x1,x3\nmov x2,x4\nmov x3,x5\nmov x4,x6\nbr x16\n");
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;static pthread_cond_t cond=PTHREAD_COND_INITIALIZER;static unsigned hotplug,vsync_count;static int64_t display_id=-1,last_timestamp;
static void *create(void *arg){return arg;}
static void destroy(void *arg){(void)arg;}
static binder_status_t callback(AIBinder *binder,transaction_code_t code,const AParcel *in,AParcel *out){
 (void)binder;int64_t display,timestamp;int32_t period;bool connected;
 if(code==1){assert(AParcel_readInt64(in,&display)==0&&AParcel_readBool(in,&connected)==0);assert(connected);pthread_mutex_lock(&lock);display_id=display;hotplug++;pthread_cond_signal(&cond);pthread_mutex_unlock(&lock);}
 else if(code==4){assert(AParcel_readInt64(in,&display)==0&&AParcel_readInt64(in,&timestamp)==0&&AParcel_readInt32(in,&period)==0);assert(timestamp>0&&period>0);pthread_mutex_lock(&lock);assert(display==display_id&&timestamp>last_timestamp);last_timestamp=timestamp;vsync_count++;pthread_cond_signal(&cond);pthread_mutex_unlock(&lock);}
 else if(code!=2)return STATUS_UNKNOWN_TRANSACTION;
 AStatus *status=AStatus_newOk();binder_status_t result=AParcel_writeStatusHeader(out,status);AStatus_delete(status);return result;
}
static void status_ok(AStatus *s){if(!s||!AStatus_isOk(s)){fprintf(stderr,"COMPOSER_ORIGINAL_PROXY_ERROR exception=%d service=%d status=%d\n",s?AStatus_getExceptionCode(s):-999,s?AStatus_getServiceSpecificError(s):-999,s?AStatus_getStatus(s):-999);abort();}AStatus_delete(s);}
static AStatus *invoke(void *lib,const char *name,void *object,uintptr_t a,uintptr_t b,uintptr_t c,uintptr_t d){void *fn=dlsym(lib,name);assert(fn);AStatus *status=NULL;call_cpp_return(fn,&status,object,a,b,c,d);return status;}
static binder_status_t transact(AIBinder *binder,unsigned code,AParcel **in,AParcel **out){return AIBinder_transact(binder,code,in,out,0);}
static AIBinder *client_binder(void *lib,const struct shared *client){
 (void)lib;
 AIBinder *binder=NULL;void **vtable=*(void***)client->object;call_cpp_return(vtable[2],&binder,client->object,0,0,0,0);assert(binder);return binder;
}
static AStatus *raw_status(AIBinder *binder,unsigned code,int64_t display,int include_display){AParcel *in=NULL,*out=NULL;assert(AIBinder_prepareTransaction(binder,&in)==0);if(include_display)assert(AParcel_writeInt64(in,display)==0);assert(transact(binder,code,&in,&out)==0);AStatus *status=NULL;assert(AParcel_readStatusHeader(out,&status)==0);AParcel_delete(out);return status;}
static unsigned count_entries(const char *path){DIR *dir=opendir(path);assert(dir);unsigned count=0;struct dirent *entry;while((entry=readdir(dir)))if(strcmp(entry->d_name,".")&&strcmp(entry->d_name,".."))count++;closedir(dir);return count;}
static int find_vendor(struct dl_phdr_info *image,size_t unused,void *opaque){(void)unused;int *found=opaque;if(strstr(image->dlpi_name,"/vendor/")||strstr(image->dlpi_name,"libhwc2on1adapter"))(*found)++;return 0;}
int main(int argc,char **argv){
 setvbuf(stdout,NULL,_IONBF,0);if(argc>1&&!strcmp(argv[1],"disabled")){int before=0,after=0;dl_iterate_phdr(find_vendor,&before);errno=0;assert(guest_composer_aidl_create_for_test()==NULL&&errno==ENOTSUP);dl_iterate_phdr(find_vendor,&after);assert(before==0&&after==0);puts("GUEST_COMPOSER_AIDL_CONTRACT_OK enabled=no no_driver_open=yes registry=no desktop_verified=no");return 0;}
 void *lib=dlopen("android.hardware.graphics.composer3-V4-ndk.so",RTLD_NOW|RTLD_LOCAL),*cpp=dlopen("libc++.so",RTLD_NOW|RTLD_LOCAL);assert(lib&&cpp);void (*release)(void*)=(void*)dlsym(cpp,"_ZNSt3__119__shared_weak_count16__release_sharedEv");assert(release);
 int remote=getenv("KEAL_VM_COMPOSER_REMOTE_TEST")!=NULL;AIBinder *binder=remote?remote_composer_acquire():guest_composer_aidl_create_for_test();if(!binder)fprintf(stderr,"COMPOSER_BACKEND_CREATE_FAILED errno=%d\n",errno);assert(binder);if(!remote){errno=0;assert(!guest_composer_aidl_create_for_test()&&errno==EBUSY);}
 void *factory=dlsym(lib,"_ZN4aidl7android8hardware8graphics9composer39IComposer10fromBinderERKN3ndk10SpAIBinderE");assert(factory);struct shared composer={0};call_cpp_return(factory,&composer,&binder,0,0,0,0);assert(composer.object&&composer.control);
 struct shared client={0};status_ok(invoke(lib,"_ZN4aidl7android8hardware8graphics9composer310BpComposer12createClientEPNSt3__110shared_ptrINS3_15IComposerClientEEE",composer.object,(uintptr_t)&client,0,0,0));assert(client.object&&client.control);
 AIBinder *client_ref=client_binder(lib,&client);
 /* Same descriptor, deliberately different C Binder class. Original factory
  * chooses original Bp proxy fallback; no descriptor collision bypass hook. */
 AStatus *second=raw_status(binder,1,0,0);assert(AStatus_getExceptionCode(second)==EX_SERVICE_SPECIFIC&&AStatus_getServiceSpecificError(second)==6);AStatus_delete(second);
 AIBinder_Class *klass=AIBinder_Class_define("android.hardware.graphics.composer3.IComposerCallback",create,destroy,callback);assert(klass);AIBinder *cb=AIBinder_new(klass,NULL);assert(cb);AParcel *in=NULL,*out=NULL;assert(AIBinder_prepareTransaction(client_ref,&in)==0);assert(AParcel_writeStrongBinder(in,cb)==0);assert(transact(client_ref,27,&in,&out)==0);AStatus *status=NULL;assert(AParcel_readStatusHeader(out,&status)==0);status_ok(status);AParcel_delete(out);assert(hotplug==1&&display_id>=0);
 int32_t active=-1;status_ok(invoke(lib,"_ZN4aidl7android8hardware8graphics9composer316BpComposerClient15getActiveConfigElPi",client.object,(uintptr_t)display_id,(uintptr_t)&active,0,0));assert(active>=0);
 int32_t width=0,height=0,period=0;
 const char *attribute="_ZN4aidl7android8hardware8graphics9composer316BpComposerClient19getDisplayAttributeEliNS3_16DisplayAttributeEPi";
 status_ok(invoke(lib,attribute,client.object,(uintptr_t)display_id,(uintptr_t)active,1,(uintptr_t)&width));status_ok(invoke(lib,attribute,client.object,(uintptr_t)display_id,(uintptr_t)active,2,(uintptr_t)&height));status_ok(invoke(lib,attribute,client.object,(uintptr_t)display_id,(uintptr_t)active,3,(uintptr_t)&period));assert(width==64&&height==64&&period==33333333);
 printf("GUEST_COMPOSER_ORIGINAL_PROXY_DISPLAY width=%d height=%d period_ns=%d active=%d display=%lld\n",width,height,period,active,(long long)display_id);
 void *color_helper=dlopen("libcolorproxy.so",RTLD_NOW|RTLD_LOCAL);if(!color_helper)fprintf(stderr,"COLOR_HELPER_DLOPEN_FAILED %s\n",dlerror());assert(color_helper);
 void (*color_proxy)(void*,int64_t)=(void*)dlsym(color_helper,"guest_test_original_color_proxy");assert(color_proxy);unsigned color_fd_base=count_entries("/proc/self/fd");color_proxy(client.object,display_id);assert(count_entries("/proc/self/fd")==color_fd_base);
 /* Bad Parcel transport must fail before ANY HAL setter/query is invoked. */
 for(unsigned repeat=0;repeat<32;repeat++)for(unsigned method=0;method<7;method++)for(unsigned variant=0;variant<2;variant++){
  unsigned codes[]={7,19,24,35,10,21,25};unsigned code=codes[method];assert(AIBinder_prepareTransaction(client_ref,&in)==0);
  if(variant){assert(AParcel_writeInt64(in,display_id)==0);if(code==24||code==35)assert(AParcel_writeInt32(in,0)==0);if(code==35)assert(AParcel_writeInt32(in,0)==0);assert(AParcel_writeInt32(in,0x1234)==0);}
  out=NULL;assert(transact(client_ref,code,&in,&out)==STATUS_BAD_VALUE);if(in)AParcel_delete(in);if(out)AParcel_delete(out);
 }
 assert(count_entries("/proc/self/fd")==color_fd_base);
 int dump_pipe[2];assert(pipe(dump_pipe)==0&&AIBinder_dump(client_ref,dump_pipe[1],NULL,0)==0);close(dump_pipe[1]);char text[16384];ssize_t got=read(dump_pipe[0],text,sizeof(text)-1);assert(got>0);text[got]=0;close(dump_pipe[0]);char *row=strstr(text,"KEAL_VM_COMPOSER_COLOR_RESULTS ");unsigned long long corrections,attributes,colors,hdrs,sets;
 assert(row&&sscanf(row,"KEAL_VM_COMPOSER_COLOR_RESULTS software_native_passthrough_defaults=%llu actual_attribute_calls=%llu actual_color_queries=%llu actual_HDR_queries=%llu actual_setColorMode_calls=%llu",&corrections,&attributes,&colors,&hdrs,&sets)==5);assert(corrections==1&&attributes==1&&colors==320&&hdrs==64&&sets==32);
 printf("GUEST_COMPOSER_COLOR_API_CORRECTION_OK software_native_passthrough_defaults=%llu actual_original_attribute_calls=%llu actual_original_color_queries=%llu actual_original_HDR_queries=%llu actual_original_setColorMode_calls=%llu malformed_Parcels_rejected=448 exact_client_FD_baseline=yes explicit_software_native_passthrough=yes original_driver_hardware_color_capability_claim=no guest_ELF_unchanged=yes registry=no desktop_verified=no\n",corrections,attributes,colors,hdrs,sets);
 dlclose(color_helper);
 int32_t max_virtual=-1;status_ok(invoke(lib,"_ZN4aidl7android8hardware8graphics9composer316BpComposerClient25getMaxVirtualDisplayCountEPi",client.object,(uintptr_t)&max_virtual,0,0,0));assert(max_virtual==0);
 for(unsigned i=0;i<64;i++){int64_t layer=-1;status_ok(invoke(lib,"_ZN4aidl7android8hardware8graphics9composer316BpComposerClient11createLayerEliPl",client.object,(uintptr_t)display_id,4,(uintptr_t)&layer,0));assert(layer>=0);status_ok(invoke(lib,"_ZN4aidl7android8hardware8graphics9composer316BpComposerClient12destroyLayerEll",client.object,(uintptr_t)display_id,(uintptr_t)layer,0,0));}
 AStatus *bad=invoke(lib,attribute,client.object,(uintptr_t)(display_id+999),(uintptr_t)active,1,(uintptr_t)&width);assert(AStatus_getExceptionCode(bad)==EX_SERVICE_SPECIFIC&&AStatus_getServiceSpecificError(bad)==2);AStatus_delete(bad);
 AStatus *unsupported=raw_status(client_ref,42,0,0);assert(AStatus_getExceptionCode(unsupported)==EX_SERVICE_SPECIFIC&&AStatus_getServiceSpecificError(unsupported)==8);AStatus_delete(unsupported);
 assert(AIBinder_prepareTransaction(client_ref,&in)==0);assert(AParcel_writeInt64(in,display_id)==0&&AParcel_writeInt32(in,123)==0);binder_status_t malformed=transact(client_ref,6,&in,&out);assert(malformed==STATUS_BAD_VALUE);if(out){AParcel_delete(out);out=NULL;}
 const char *vsync="_ZN4aidl7android8hardware8graphics9composer316BpComposerClient15setVsyncEnabledElb";status_ok(invoke(lib,vsync,client.object,(uintptr_t)display_id,1,0,0));
 pthread_mutex_lock(&lock);struct timespec deadline;clock_gettime(CLOCK_REALTIME,&deadline);deadline.tv_sec+=3;while(vsync_count<3){if(pthread_cond_timedwait(&cond,&lock,&deadline))break;}unsigned observed=vsync_count;pthread_mutex_unlock(&lock);assert(observed>=3);status_ok(invoke(lib,vsync,client.object,(uintptr_t)display_id,0,0,0));
 if(remote&&getenv("KEAL_VM_COMPOSER_REMOTE_CRASH_TEST")){remote_composer_finished();puts("GUEST_COMPOSER_REMOTE_PROCESS_EXIT_OK refs_intentionally_live=yes no_client_destructors_run=yes real_process_exit_cleanup_required=yes desktop_verified=no");fflush(stdout);_exit(0);}
 AIBinder_decStrong(client_ref);release(client.control);AIBinder_decStrong(cb);release(composer.control);AIBinder_decStrong(binder);
 if(remote){remote_composer_finished();printf("GUEST_COMPOSER_REMOTE_QUERY_OK original_BpComposer+Client=yes actual_HWC_queries=yes real_layer_cycles=64 hotplug=%u monotonic_real_vsyncs=%u actual_Binder_process_boundary=yes HAL_registry=no desktop_verified=no\n",hotplug,observed);return 0;}
 /* Ownership really released; a second original backend can open/close. */
 unsigned fd_base=count_entries("/proc/self/fd"),thread_base=0;
 for(unsigned retry=0;retry<200;retry++){thread_base=count_entries("/proc/self/task");if(thread_base==1)break;usleep(1000);}assert(thread_base==1);
 for(unsigned cycle=0;cycle<65;cycle++){
  AIBinder *again=guest_composer_aidl_create_for_test();assert(again);AIBinder_decStrong(again);
  unsigned threads=0;for(unsigned retry=0;retry<200;retry++){threads=count_entries("/proc/self/task");if(threads==thread_base)break;usleep(1000);}assert(threads==thread_base&&count_entries("/proc/self/fd")==fd_base);
 }
 printf("GUEST_COMPOSER_BACKEND_LIFETIME_OK real_open_close_cycles=65 threads=%u fds=%u exact_baseline=yes\n",thread_base,fd_base);
 printf("GUEST_COMPOSER_AIDL_CONTRACT_OK original_BpComposer+Client=yes actual_HWC_queries=yes real_layer_cycles=64 hotplug=%u monotonic_real_vsyncs=%u duplicate_client=NO_RESOURCES bad_display=BAD_DISPLAY malformed=BAD_VALUE optional_overlay=UNSUPPORTED commands=restricted stable_version=unclaimed registry=no host_display=no desktop_verified=no\n",hotplug,observed);return 0;
}
