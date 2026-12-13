/* Independent bounded AIDL wire producer -> real C Composer backend ->
 * unchanged HWC2-on-1 -> original stream -> fresh consumer original mapper.
 * Queries separately verified by original Bp proxies in composer-aidl probe.
 * NOT a claim of full stable AIDL/SF/display compatibility. */
#define _GNU_SOURCE 1
#include <android/binder_ibinder.h>
#include <android/binder_parcel.h>
#include <android/binder_status.h>
#include <android/hardware_buffer.h>
#include "guest_composer_aidl.h"
#include "guest_composer_remote_fixture.h"
static void binder_send_ahb(AHardwareBuffer*);
#define KEAL_VM_COMPOSER_FRAME_CALLBACK binder_send_ahb
#define KEAL_VM_HWC_FRAME_ENTRY original_frame_component_main
#include "guest_hwc_stream_frame_probe.c"
#undef KEAL_VM_HWC_FRAME_ENTRY
#undef KEAL_VM_COMPOSER_FRAME_CALLBACK
static AIBinder *composer_binder,*client;
static uint64_t aidl_display;
static void *aidl_create(void *argument){return argument;}
static void aidl_destroy(void *argument){(void)argument;}
static binder_status_t frame_callback(AIBinder *binder,transaction_code_t code,const AParcel *in,AParcel *out){
 (void)binder;if(code!=1)return STATUS_UNKNOWN_TRANSACTION;int64_t display;bool connected;assert(AParcel_readInt64(in,&display)==0&&AParcel_readBool(in,&connected)==0&&connected);aidl_display=(uint64_t)display;AStatus *status=AStatus_newOk();binder_status_t result=AParcel_writeStatusHeader(out,status);AStatus_delete(status);return result;
}
static int32_t begin(AParcel *parcel){int32_t start=AParcel_getDataPosition(parcel);assert(AParcel_writeInt32(parcel,0)==0);return start;}
static void finish(AParcel *parcel,int32_t start){int32_t end=AParcel_getDataPosition(parcel);assert(end>=start+4);assert(AParcel_setDataPosition(parcel,start)==0);assert(AParcel_writeInt32(parcel,end-start)==0);assert(AParcel_setDataPosition(parcel,end)==0);}
static AParcel *call(AIBinder *binder,unsigned code,AParcel **in){AParcel *out=NULL;assert(AIBinder_transact(binder,code,in,&out,0)==0);AStatus *status=NULL;assert(AParcel_readStatusHeader(out,&status)==0);if(!AStatus_isOk(status))fprintf(stderr,"COMPOSER_FRAME_AIDL_ERROR code=%u exception=%d service=%d\n",code,AStatus_getExceptionCode(status),AStatus_getServiceSpecificError(status));assert(AStatus_isOk(status));AStatus_delete(status);return out;}
struct frame_offsets {int32_t base,command,slot,ints,magic;};
static struct frame_offsets offsets;
static void (*frame_layer_writer)(AParcel*);
static void write_frame_with_fence(AParcel *in,const struct native_wire *handle,int cached,int present,int fence){
 offsets.base=AParcel_getDataPosition(in);assert(AParcel_writeInt32(in,1)==0);assert(AParcel_writeInt32(in,1)==0);int32_t command=begin(in);offsets.command=command;assert(AParcel_writeInt64(in,(int64_t)aidl_display)==0);if(frame_layer_writer)frame_layer_writer(in);else assert(AParcel_writeInt32(in,0)==0); /* default: no layers */
 assert(AParcel_writeInt32(in,-1)==0); /* optional matrix absent */
 assert(AParcel_writeInt32(in,0)==0); /* brightness absent */
 assert(AParcel_writeInt32(in,1)==0);int32_t target=begin(in);assert(AParcel_writeInt32(in,1)==0);int32_t buffer=begin(in);offsets.slot=AParcel_getDataPosition(in);assert(AParcel_writeInt32(in,0)==0); /* cache slot0 */
 assert(AParcel_writeInt32(in,cached?0:1)==0);
 if(!cached){int32_t native=begin(in);assert(AParcel_writeInt32(in,1)==0);assert(AParcel_writeParcelFileDescriptor(in,handle->data[0])==0);offsets.ints=AParcel_getDataPosition(in);assert(AParcel_writeInt32(in,8)==0);offsets.magic=AParcel_getDataPosition(in);for(unsigned i=0;i<8;i++)assert(AParcel_writeInt32(in,handle->data[i+1])==0);finish(in,native);}
 assert(AParcel_writeParcelFileDescriptor(in,fence)==0);finish(in,buffer);assert(AParcel_writeInt32(in,0)==0);assert(AParcel_writeInt32(in,0)==0);assert(AParcel_writeFloat(in,1.0f)==0);finish(in,target);
 assert(AParcel_writeInt32(in,0)==0&&AParcel_writeInt32(in,0)==0); /* output buffer + expected timestamp absent */
 assert(AParcel_writeBool(in,true)==0&&AParcel_writeBool(in,true)==0&&AParcel_writeBool(in,present!=0)==0&&AParcel_writeBool(in,false)==0);assert(AParcel_writeInt32(in,0)==0);finish(in,command);
}
static void write_frame(AParcel *in,const struct native_wire *handle,int cached,int present){write_frame_with_fence(in,handle,cached,present,-1);}
static void assert_command_error(AParcel *out,int expected){
 int32_t count,present,tag;assert(AParcel_readInt32(out,&count)==0&&count==1&&AParcel_readInt32(out,&present)==0&&present==1&&AParcel_readInt32(out,&tag)==0&&tag==0&&AParcel_readInt32(out,&present)==0&&present==1);
 void *library=dlopen("android.hardware.graphics.composer3-V4-ndk.so",RTLD_NOW|RTLD_LOCAL);assert(library);
 int (*read_error)(void*,const AParcel*)=(void*)dlsym(library,"_ZN4aidl7android8hardware8graphics9composer312CommandError14readFromParcelEPK7AParcel");assert(read_error);struct {int32_t index,error;} decoded={-1,-1};assert(read_error(&decoded,out)==0&&decoded.index==0&&decoded.error==expected&&AParcel_getDataPosition(out)==AParcel_getDataSize(out));dlclose(library);
}
/* Malformed commands must not publish a cached FD or leave parcel duplicates
 * behind. Valid unsupported data is distinguished from transport BAD_VALUE. */
static void negative_commands(const struct native_wire *handle){
 unsigned baseline=count_entries("/proc/self/fd");
 for(unsigned iteration=0;iteration<128;iteration++){
  for(unsigned test=0;test<7;test++){
   AParcel *in=NULL,*out=NULL;assert(AIBinder_prepareTransaction(client,&in)==0);
   write_frame(in,handle,test==5,1);int32_t end=AParcel_getDataPosition(in),where=offsets.command,value=0;int service=0;
   switch(test){
   case 0:value=3;break; /* invalid sized parcelable */
   case 1:value=INT32_MAX;break;
   case 2:where=offsets.slot;value=64;service=4;break;
   case 3:where=offsets.magic;value=0;service=4;break;
   case 4:where=offsets.ints;value=9;service=8;break;
   case 5:where=offsets.slot;value=1;service=4;break; /* uncached slot */
   case 6:where=offsets.command+4;value=(int32_t)(aidl_display+99);service=2;break;
   }
   assert(AParcel_setDataPosition(in,where)==0&&AParcel_writeInt32(in,value)==0&&AParcel_setDataPosition(in,end)==0);
   binder_status_t result=AIBinder_transact(client,5,&in,&out,0);
   if(service){assert(result==0);AStatus *status=NULL;assert(AParcel_readStatusHeader(out,&status)==0);if(test==5||test==6){assert(AStatus_isOk(status));assert_command_error(out,service);}else assert(AStatus_getExceptionCode(status)==EX_SERVICE_SPECIFIC&&AStatus_getServiceSpecificError(status)==service);AStatus_delete(status);}
   else assert(result==STATUS_BAD_VALUE);
   if(in)AParcel_delete(in);if(out)AParcel_delete(out);
  }
 }
 assert(count_entries("/proc/self/fd")==baseline);
 printf("GUEST_COMPOSER_COMMAND_NEGATIVE_OK malformed_and_rejected=896 fd_count_exact=%u no_cached_FD_published=yes\n",baseline);
}
static void start_fresh_frame_consumer(void);
#include "guest_composer_layer_commands.inc"
#include "guest_composer_layer_buffers.inc"
#include "guest_composer_present_tests.inc"
#include "guest_composer_fence_tests.inc"
static const char *producer_executable;
static void start_fresh_frame_consumer(void){
 int pair[2];assert(socketpair(AF_UNIX,SOCK_STREAM,0,pair)==0);control_socket=pair[0];char number[32],linker[4096];snprintf(number,sizeof(number),"%d",pair[1]);snprintf(linker,sizeof(linker),"%s/libguestlinker.so",getenv("KEAL_VM_NATIVE_DIR"));consumer_pid=fork();assert(consumer_pid>=0);
 if(!consumer_pid){for(int fd=3;fd<1024;fd++)if(fd!=pair[1])syscall(SYS_close,fd);execl(linker,linker,producer_executable,"consumer",number,(char*)NULL);_exit(127);}
 close(pair[1]);char ready;full_read(control_socket,&ready,1);assert(ready=='R');
}
static void test_present_without_target(void){
 AParcel *in=NULL;assert(AIBinder_prepareTransaction(client,&in)==0);layer_i32(in,1);layer_i32(in,1);int32_t command=begin(in);layer_i64(in,(int64_t)aidl_display);layer_i32(in,0);layer_i32(in,-1);for(unsigned i=0;i<6;i++)layer_i32(in,0);layer_i32(in,1);layer_i32(in,0);layer_i32(in,0);finish(in,command);
 AParcel *out=call(client,5,&in);assert_command_error(out,7);AParcel_delete(out);puts("GUEST_COMPOSER_PRESENT_NO_TARGET_OK CommandError=NOT_VALIDATED original_generated_reader=yes no_fake_present=yes");
}
static void binder_send_ahb(AHardwareBuffer *buffer){
 void *window=dlopen("libnativewindow.so",RTLD_NOW|RTLD_LOCAL);assert(window);const struct native_wire *(*get_handle)(const AHardwareBuffer*)=(void*)dlsym(window,"AHardwareBuffer_getNativeHandle");assert(get_handle);const struct native_wire *handle=get_handle(buffer);assert(handle&&handle->version==12&&handle->fds==1&&handle->ints==8);
 negative_commands(handle);
 if(getenv("KEAL_VM_COMPOSER_PRESENT_TEST"))test_present_codec_fixture(handle);
 if(getenv("KEAL_VM_COMPOSER_FENCE_TEST"))test_composer_acquire_fences(handle);
 if(getenv("KEAL_VM_COMPOSER_LAYER_BUFFER_TEST"))test_layer_buffer_commands(handle);
 if(getenv("KEAL_VM_COMPOSER_LAYER_TEST"))setup_original_client_layers();
 /* Start the real stream consumer AFTER the unrelated rejection suite. Its
  * 10s actual-frame timeout is preserved, not enlarged to hide stalled IPC. */
 if(consumer_pid<0)start_fresh_frame_consumer();
 if(getenv("KEAL_VM_COMPOSER_FENCE_TEST"))submit_fenced_late_pixel_frame(handle);else{AParcel *initial=NULL;assert(AIBinder_prepareTransaction(client,&initial)==0);write_frame(initial,handle,0,0);AParcel *initial_out=call(client,5,&initial);int32_t initial_count=-1;assert(AParcel_readInt32(initial_out,&initial_count)==0&&initial_count==0);AParcel_delete(initial_out);}
 for(unsigned attempt=0;attempt<100;attempt++){
  AParcel *in=NULL;assert(AIBinder_prepareTransaction(client,&in)==0);write_frame(in,handle,1,1);AParcel *out=call(client,5,&in);read_cpu_present_results(out);AParcel_delete(out);
  struct pollfd ready={.fd=control_socket,.events=POLLIN};int result=poll(&ready,1,5);assert(result>=0);if(result){char ack;full_read(control_socket,&ack,1);assert(ack=='P');return;}
 }
 assert(!"AIDL/HWC frame never reached fresh consumer");
}
int main(int argc,char **argv){
 setvbuf(stdout,NULL,_IONBF,0);if(argc>1&&!strcmp(argv[1],"consumer"))return consumer(atoi(argv[2]));
 composer_binder=getenv("KEAL_VM_COMPOSER_REMOTE_TEST")?remote_composer_acquire():guest_composer_aidl_create_for_test();assert(composer_binder);AParcel *in=NULL;assert(AIBinder_prepareTransaction(composer_binder,&in)==0);AParcel *out=call(composer_binder,1,&in);assert(AParcel_readStrongBinder(out,&client)==0&&client);AParcel_delete(out);if(getenv("KEAL_VM_COMPOSER_REMOTE_TEST"))remote_associate(client,"android.hardware.graphics.composer3.IComposerClient");
 AIBinder_Class *klass=AIBinder_Class_define("android.hardware.graphics.composer3.IComposerCallback",aidl_create,aidl_destroy,frame_callback);assert(klass);AIBinder *cb=AIBinder_new(klass,NULL);assert(cb);assert(AIBinder_prepareTransaction(client,&in)==0);assert(AParcel_writeStrongBinder(in,cb)==0);out=call(client,27,&in);AParcel_delete(out);
 /* Set the real compatibility operation BEFORE the original EGL shader
  * renders; the fresh original mapper must still see the exact red/green frame. */
 assert(AIBinder_prepareTransaction(client,&in)==0&&AParcel_writeInt64(in,(int64_t)aidl_display)==0);out=call(client,7,&in);int32_t colors,native;assert(AParcel_readInt32(out,&colors)==0&&colors==1&&AParcel_readInt32(out,&native)==0&&native==0&&AParcel_getDataPosition(out)==AParcel_getDataSize(out));AParcel_delete(out);
 assert(AIBinder_prepareTransaction(client,&in)==0&&AParcel_writeInt64(in,(int64_t)aidl_display)==0&&AParcel_writeInt32(in,0)==0&&AParcel_writeInt32(in,0)==0);out=call(client,35,&in);assert(AParcel_getDataPosition(out)==AParcel_getDataSize(out));AParcel_delete(out);
 test_present_without_target();
 producer_executable=argv[0];char *args[]={argv[0],"dispatcher",NULL};assert(original_graphics_pipeline_main(2,args)==0);int status;assert(waitpid(consumer_pid,&status,0)==consumer_pid&&WIFEXITED(status)&&WEXITSTATUS(status)==0);close(control_socket);
 verify_original_present_queries();
 puts("GUEST_COMPOSER_NATIVE_COLOR_FRAME_OK software_native_passthrough=yes actual_original_setColorMode=yes applied_before_original_shader=yes fresh_original_mapper_red_green_exact=yes original_driver_color_capability_claim=no registry=no desktop_verified=no");
 AIBinder_decStrong(client);AIBinder_decStrong(cb);AIBinder_decStrong(composer_binder);
 if(getenv("KEAL_VM_COMPOSER_REMOTE_TEST")){remote_composer_finished();puts("GUEST_COMPOSER_REMOTE_FRAME_OK actual_Binder_process_boundary=yes native_FD_parcel=yes real_original_HWC_present=yes fresh_exec_consumer=yes HAL_registry=no desktop_verified=no");}
 puts("GUEST_COMPOSER_AIDL_FRAME_OK Binder_transaction=real one_display_client_target=real native_FD_parcel=real original_HWC2_validate_accept_present=yes fresh_consumer_pixels=red-green close=joined cached_slot=yes layer_buffer_commands=pinned_completed_before_HWC registry=no SurfaceFlinger_driven=no host_display=no desktop_verified=no");return 0;
}
