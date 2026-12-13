/* Actual original-HWC synchronous outputs and, separately, explicit codec
 * fixture round trips with real kernel FDs. Never conflate the latter with
 * positive fence support of the original CPU HAL. */
#include "kernel_sync_file_fixture.h"
#include "guest_composer_present_codec_fixture.h"
#include <sys/eventfd.h>
static unsigned backend_descriptor_count(void);
static unsigned cpu_present_results;
static void read_cpu_present_results(AParcel *out){
 int32_t count,presence,tag,size,layers;int64_t display;
 assert(AParcel_readInt32(out,&count)==0&&count==1); /* no invalid -1 PresentFence payload */
 assert(AParcel_readInt32(out,&presence)==0&&presence==1&&AParcel_readInt32(out,&tag)==0&&tag==4&&AParcel_readInt32(out,&presence)==0&&presence==1);
 int32_t start=AParcel_getDataPosition(out);assert(AParcel_readInt32(out,&size)==0&&size>=16&&AParcel_readInt64(out,&display)==0&&display==(int64_t)aidl_display&&AParcel_readInt32(out,&layers)==0&&layers==0);
 assert(AParcel_getDataPosition(out)==start+size&&AParcel_getDataPosition(out)==AParcel_getDataSize(out));cpu_present_results++;
}
static void verify_original_present_queries(void){
 char *text=read_layer_dump(),*row=strstr(text,"KEAL_VM_COMPOSER_PRESENT_RESULTS ");unsigned long long presents,queries,entries,releases,retire;
 assert(row&&sscanf(row,"KEAL_VM_COMPOSER_PRESENT_RESULTS actual_present_calls=%llu actual_release_query_calls=%llu observed_release_entries=%llu observed_release_FDs=%llu observed_present_FDs=%llu",&presents,&queries,&entries,&releases,&retire)==5);free(text);
 assert(presents>0&&presents==cpu_present_results&&queries==presents*2&&releases==0&&retire==0);
 char *color_text=read_layer_dump(),*color_row=strstr(color_text,"KEAL_VM_COMPOSER_COLOR_RESULTS ");unsigned long long defaults,attributes,color_queries,hdr_queries,sets;
 assert(color_row&&sscanf(color_row,"KEAL_VM_COMPOSER_COLOR_RESULTS software_native_passthrough_defaults=%llu actual_attribute_calls=%llu actual_color_queries=%llu actual_HDR_queries=%llu actual_setColorMode_calls=%llu",&defaults,&attributes,&color_queries,&hdr_queries,&sets)==5);free(color_text);assert(defaults==1&&attributes==1&&color_queries==4&&hdr_queries==0&&sets==1);
 printf("GUEST_COMPOSER_PRESENT_RESULTS_OK real_original_HWC_getReleaseFences=yes actual_present_calls=%llu actual_release_query_calls=%llu raw_release_entries=%llu CPU_minus_one_present_fence_omitted=yes explicit_empty_ReleaseFences=yes positive_original_HAL_fences=0 no_fabricated_FDs=yes desktop_verified=no\n",presents,queries,entries);
}
struct decoded_scalar_fence {int64_t id;int32_t fd,pad;};
_Static_assert(sizeof(struct decoded_scalar_fence)==16,"pinned original scalar fence parcelable ABI");
static void decode_positive_codec(AParcel *out,int original_fd,struct decoded_scalar_fence result[3]){
 int32_t count,presence,tag,size,layers;assert(AParcel_readInt32(out,&count)==0&&count==2);
 void *lib=dlopen("android.hardware.graphics.composer3-V4-ndk.so",RTLD_NOW|RTLD_LOCAL);assert(lib);
 int (*present_read)(void*,const AParcel*)=(void*)dlsym(lib,"_ZN4aidl7android8hardware8graphics9composer312PresentFence14readFromParcelEPK7AParcel");
 int (*layer_read)(void*,const AParcel*)=(void*)dlsym(lib,"_ZN4aidl7android8hardware8graphics9composer313ReleaseFences5Layer14readFromParcelEPK7AParcel");assert(present_read&&layer_read);
 assert(AParcel_readInt32(out,&presence)==0&&presence==1&&AParcel_readInt32(out,&tag)==0&&tag==3&&AParcel_readInt32(out,&presence)==0&&presence==1);
 /* Flat scalar ABI output storage only, not a fabricated Binder/C++ interface.
  * Initialize FD ownership to -1 as the original generated reader requires;
  * every returned FD is explicitly closed after its kernel status is tested. */
 result[0]=(struct decoded_scalar_fence){.fd=-1};assert(present_read(&result[0],out)==0&&result[0].id==9001&&result[0].fd>=0);
 assert(AParcel_readInt32(out,&presence)==0&&presence==1&&AParcel_readInt32(out,&tag)==0&&tag==4&&AParcel_readInt32(out,&presence)==0&&presence==1);
 int32_t start=AParcel_getDataPosition(out);int64_t display;assert(AParcel_readInt32(out,&size)==0&&AParcel_readInt64(out,&display)==0&&display==9001&&AParcel_readInt32(out,&layers)==0&&layers==2);
 for(unsigned i=1;i<3;i++){assert(AParcel_readInt32(out,&presence)==0&&presence==1);result[i]=(struct decoded_scalar_fence){.fd=-1};assert(layer_read(&result[i],out)==0&&result[i].id==(i==1?601:603)&&result[i].fd>=0);}
 assert(AParcel_getDataPosition(out)==start+size&&AParcel_getDataPosition(out)==AParcel_getDataSize(out));
 for(unsigned i=0;i<3;i++){assert(kernel_fence_status(result[i].fd)==0&&(fcntl(result[i].fd,F_GETFD)&FD_CLOEXEC));struct stat a,b;assert(fstat(result[i].fd,&a)==0&&fstat(original_fd,&b)==0&&a.st_dev==b.st_dev&&a.st_ino==b.st_ino);}
 dlclose(lib);
}
static void test_present_codec_fixture(const struct native_wire *handle){
 assert(getenv("KEAL_VM_TEST_SYNC_DEVICE_FD"));int remote=getenv("KEAL_VM_COMPOSER_REMOTE_TEST")!=NULL;AIBinder *fixture=remote?remote_relay:NULL;
 if(!remote){AIBinder_Class *klass=AIBinder_Class_define("keal.vm.test.PresentCodec",aidl_create,aidl_destroy,present_codec_fixture_dispatch);assert(klass);fixture=AIBinder_new(klass,NULL);assert(fixture);}
 unsigned client_base=count_entries("/proc/self/fd"),backend_base=backend_descriptor_count();struct kernel_fence_source source=kernel_fence_source_open();
 for(unsigned cycle=0;cycle<32;cycle++){
  int fd=kernel_fence_create(source);assert(kernel_fence_status(fd)==0);AParcel *in=NULL;assert(AIBinder_prepareTransaction(fixture,&in)==0&&AParcel_writeParcelFileDescriptor(in,fd)==0);AParcel *out=call(fixture,5,&in);struct decoded_scalar_fence decoded[3];decode_positive_codec(out,fd,decoded);AParcel_delete(out);
  /* Force an actual NDK Binder callback error AFTER serializing three real
   * outbound FD duplicates. Both local and remote paths must release them. */
  in=NULL;out=NULL;assert(AIBinder_prepareTransaction(fixture,&in)==0&&AParcel_writeParcelFileDescriptor(in,fd)==0);assert(AIBinder_transact(fixture,6,&in,&out,0)==STATUS_BAD_VALUE);if(in)AParcel_delete(in);if(out)AParcel_delete(out);assert(kernel_fence_status(fd)==0);
  kernel_fence_signal(source,fd);for(unsigned i=0;i<3;i++){assert(kernel_fence_status(decoded[i].fd)==1);assert(close(decoded[i].fd)==0);}assert(kernel_fence_status(fd)==1);close(fd);
 }
 int pipefd[2],pair[2];assert(pipe2(pipefd,O_CLOEXEC)==0&&socketpair(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0,pair)==0);int event=eventfd(1,EFD_CLOEXEC);assert(event>=0);assert(write(pipefd[1],"R",1)==1&&write(pair[1],"R",1)==1);
 int invalid[]={pipefd[0],event,handle->data[0],pair[0]};
 for(unsigned i=0;i<4;i++){AParcel *in=NULL,*out=NULL;assert(AIBinder_prepareTransaction(fixture,&in)==0&&AParcel_writeParcelFileDescriptor(in,invalid[i])==0);assert(AIBinder_transact(fixture,5,&in,&out,0)==STATUS_BAD_VALUE);if(in)AParcel_delete(in);if(out)AParcel_delete(out);}
 close(pipefd[0]);close(pipefd[1]);close(pair[0]);close(pair[1]);close(event);kernel_fence_source_close(source);
 assert(count_entries("/proc/self/fd")==client_base&&backend_descriptor_count()==backend_base);if(!remote)AIBinder_decStrong(fixture);
 printf("GUEST_COMPOSER_PRESENT_CODEC_FIXTURE_OK cycles=32 real_kernel_sync_files=yes original_generated_present_and_release_scalar_readers=yes positive_FDs_per_reply=3 real_NDK_post_serialize_failure_cleanup_cycles=32 minus_one_release_entry_filtered=yes sender_owned_original_retained=yes receiver_FDs_follow_actual_signal=yes readable_non_sync_types_rejected=4 exact_client_and_server_FD_baselines=yes remote=%s fixture_only=yes positive_original_HAL_fence_claim=no HAL_registry=no desktop_verified=no\n",remote?"yes":"no");
}
