/* Real kernel sync_file FDs -> AParcel -> optional private Binder process
 * boundary -> production acquire wait -> original HAL. Provider UAPI remains
 * strictly a development fixture, not part of the compatibility library. */
#include "kernel_sync_file_fixture.h"
#include <sys/eventfd.h>
#include <pthread.h>
#include <time.h>
static int64_t fence_test_ns(void){struct timespec t;assert(clock_gettime(CLOCK_MONOTONIC,&t)==0);return (int64_t)t.tv_sec*1000000000LL+t.tv_nsec;}
static unsigned backend_descriptor_count(void){char *text=read_layer_dump();char *row=strstr(text,"KEAL_VM_COMPOSER_BACKEND_FDS open=");unsigned count=0;assert(row&&sscanf(row,"KEAL_VM_COMPOSER_BACKEND_FDS open=%u",&count)==1);free(text);return count;}
static void assert_no_layer_buffer_cached(void){char *text=read_layer_dump();assert(!strstr(text,"KEAL_VM_LAYER_BUFFER "));free(text);}
static void fence_frame_command(const struct native_wire *handle,int cached,int fence,int expected){
 AParcel *in=NULL;assert(AIBinder_prepareTransaction(client,&in)==0);write_frame_with_fence(in,handle,cached,0,fence);AParcel *out=call(client,5,&in);
 if(expected)assert_command_error(out,expected);else{int32_t count;assert(AParcel_readInt32(out,&count)==0&&count==0&&AParcel_getDataPosition(out)==AParcel_getDataSize(out));}AParcel_delete(out);
}
struct delayed_kernel_signal {struct kernel_fence_source source;int fd;long delay_ns;int64_t signaled_ns;};
static void *delayed_kernel_signal_main(void *opaque){
 struct delayed_kernel_signal *signal=opaque;struct timespec delay={.tv_nsec=signal->delay_ns};while(nanosleep(&delay,&delay)&&errno==EINTR){}
 kernel_fence_signal(signal->source,signal->fd);signal->signaled_ns=fence_test_ns();return NULL;
}
static void check_delayed_fence(const struct native_wire *handle,struct kernel_fence_source source,int target){
 int fd=kernel_fence_create(source);assert(kernel_fence_status(fd)==0);struct delayed_kernel_signal signal={.source=source,.fd=fd,.delay_ns=60000000};pthread_t thread;
 int64_t start=fence_test_ns();assert(pthread_create(&thread,NULL,delayed_kernel_signal_main,&signal)==0);
 if(target)fence_frame_command(handle,0,fd,0);else send_buffer(handle,0,fd,0,0,0);
 int64_t elapsed=fence_test_ns()-start;int status=kernel_fence_status(fd);assert(pthread_join(thread,NULL)==0);
 assert(status==1&&elapsed>=20000000LL&&elapsed<2000000000LL);assert(close(fd)==0);
}
static const struct native_wire *deadline_layer_handle;static int deadline_layer_fence;
static void write_deadline_test_layer(AParcel *in){layer_i32(in,1);write_layer_buffer(in,buffer_layer,deadline_layer_handle,0,deadline_layer_fence,0);}
static void test_shared_command_deadline(const struct native_wire *handle,struct kernel_fence_source source,int target_pending){
 int layer_pending=kernel_fence_create(source);assert(kernel_fence_status(layer_pending)==0);
 struct delayed_kernel_signal signal={.source=source,.fd=layer_pending,.delay_ns=180000000};pthread_t thread;
 deadline_layer_handle=handle;deadline_layer_fence=layer_pending;frame_layer_writer=write_deadline_test_layer;
 int64_t start=fence_test_ns();assert(pthread_create(&thread,NULL,delayed_kernel_signal_main,&signal)==0);fence_frame_command(handle,0,target_pending,6);int64_t elapsed=fence_test_ns()-start;
 frame_layer_writer=NULL;assert(pthread_join(thread,NULL)==0);assert(kernel_fence_status(layer_pending)==1&&kernel_fence_status(target_pending)==0);
 assert(signal.signaled_ns-start>=150000000LL&&signal.signaled_ns-start<250000000LL);assert(elapsed>=220000000LL&&elapsed<350000000LL);close(layer_pending);
 assert_no_layer_buffer_cached();fence_frame_command(handle,1,-1,4);
 printf("GUEST_COMPOSER_ACQUIRE_SHARED_DEADLINE_OK real_sync_files=2 layer_signal_ns=%lld total_ns=%lld one_250ms_budget=yes no_earlier_layer_mutation=yes\n",(long long)(signal.signaled_ns-start),(long long)elapsed);
}
static void test_composer_acquire_fences(const struct native_wire *handle){
 assert(getenv("KEAL_VM_TEST_SYNC_DEVICE_FD"));unsigned client_base=count_entries("/proc/self/fd"),backend_base=backend_descriptor_count();
 struct kernel_fence_source source=kernel_fence_source_open();AParcel *in=NULL;assert(AIBinder_prepareTransaction(client,&in)==0);layer_i64(in,(int64_t)aidl_display);layer_i32(in,2);AParcel *out=call(client,1,&in);assert(AParcel_readInt64(out,&buffer_layer)==0);AParcel_delete(out);
 int pipefd[2],pair[2];assert(pipe2(pipefd,O_CLOEXEC)==0&&socketpair(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0,pair)==0);int event=eventfd(0,EFD_CLOEXEC);assert(event>=0);
 int invalid[]={pipefd[0],event,handle->data[0],pair[0]};
 for(unsigned iteration=0;iteration<16;iteration++)for(unsigned type=0;type<4;type++){
  send_buffer(handle,0,invalid[type],0,8,0);fence_frame_command(handle,0,invalid[type],8);
 }
 close(pipefd[0]);close(pipefd[1]);close(pair[0]);close(pair[1]);close(event);assert_no_layer_buffer_cached();
 int pending=kernel_fence_create(source);assert(kernel_fence_status(pending)==0);
 int64_t before=fence_test_ns();send_buffer(handle,0,pending,0,6,0);int64_t elapsed=fence_test_ns()-before;assert(elapsed>=150000000LL&&elapsed<2000000000LL&&kernel_fence_status(pending)==0);
 send_buffer(NULL,0,-1,0,4,0);assert_no_layer_buffer_cached();
 before=fence_test_ns();fence_frame_command(handle,0,pending,6);elapsed=fence_test_ns()-before;assert(elapsed>=150000000LL&&elapsed<2000000000LL&&kernel_fence_status(pending)==0);
 fence_frame_command(handle,1,-1,4); /* timeout did not publish target cache */
 before=fence_test_ns();send_buffer(handle,0,pending,2,3,0);elapsed=fence_test_ns()-before;assert(elapsed<200000000LL);assert_no_layer_buffer_cached(); /* stale second ID preflight precedes waiting/mutation */
 test_shared_command_deadline(handle,source,pending);
 check_delayed_fence(handle,source,0);verify_buffer_dump(handle,1,0);
 send_buffer(handle,1,pending,0,6,0);verify_buffer_dump(handle,1,0); /* existing cache unchanged on timeout */
 int ready=kernel_fence_create(source);kernel_fence_signal(source,ready);assert(kernel_fence_status(ready)==1);int sent=fcntl(ready,F_DUPFD_CLOEXEC,0);assert(sent>=0);
 send_buffer(handle,1,sent,0,0,0);close(sent);assert(kernel_fence_status(ready)==1);close(ready);verify_buffer_dump(handle,3,1);
 assert(AIBinder_prepareTransaction(client,&in)==0);layer_i64(in,(int64_t)aidl_display);layer_i64(in,buffer_layer);out=call(client,3,&in);AParcel_delete(out);assert_no_layer_buffer_cached();
 check_delayed_fence(handle,source,1); /* original HWC client target also waits */
 ready=kernel_fence_create(source);kernel_fence_signal(source,ready);fence_frame_command(handle,1,ready,0);assert(kernel_fence_status(ready)==1);close(ready);close(pending);kernel_fence_source_close(source);
 unsigned client_after=count_entries("/proc/self/fd"),backend_after=backend_descriptor_count();int remote=getenv("KEAL_VM_COMPOSER_REMOTE_TEST")!=NULL;
 /* Exactly one target FD is deliberately live until normal client teardown.
  * Backend count comes from its own /proc in BOTH local and remote tests. */
 assert(client_after==client_base+(remote?0u:1u));assert(backend_after==backend_base+1);
 printf("GUEST_COMPOSER_REAL_ACQUIRE_FENCE_OK kernel_sync_file=yes original_fd_still_caller_owned=yes pending_and_signaled_ioctl_observed=yes delayed_signal_waited=yes non_sync_types_rejected=4 negative_commands=128 timeout_before_target_and_layer_cache=yes existing_cache_preserved=yes stale_ID_preflight_before_wait=yes exact_client_and_backend_FD_baselines=yes owned_target_FDs=1 command_budget_ms=250 common_deadline_verified=yes remote=%s host_GPU_submission=no fixture_in_APK=no desktop_verified=no\n",remote?"yes":"no");
}

struct late_pixel_signal {struct kernel_fence_source source;int fence,backing;off_t offset;uint8_t pixels[16*16*4];};
static void write_late_pixels(int fd,const void *data,size_t size,off_t offset){const uint8_t *bytes=data;while(size){ssize_t written=pwrite(fd,bytes,size,offset);if(written<0&&errno==EINTR)continue;assert(written>0);bytes+=written;size-=(size_t)written;offset+=written;}}
static void *late_pixel_signal_main(void *opaque){
 struct late_pixel_signal *s=opaque;struct timespec delay={.tv_nsec=80000000};while(nanosleep(&delay,&delay)&&errno==EINTR){}
 write_late_pixels(s->backing,s->pixels,sizeof(s->pixels),s->offset);kernel_fence_signal(s->source,s->fence);return NULL;
}
static void submit_fenced_late_pixel_frame(const struct native_wire *handle){
 struct late_pixel_signal late={.source=kernel_fence_source_open(),.backing=handle->data[0],.offset=handle->data[4]};
 assert(late.offset>=0&&(int64_t)late.offset+(int64_t)sizeof(late.pixels)<=handle->data[3]);
 assert(pread(late.backing,late.pixels,sizeof(late.pixels),late.offset)==sizeof(late.pixels));
 /* Known fixed 16x16 fixture: these are the REAL original-rendered pixels
  * required by the fresh original mapper consumer, not synthesized colors. */
 assert(late.pixels[(8*16+8)*4]==255&&late.pixels[(14*16+1)*4+1]==255);
 uint8_t poison[sizeof(late.pixels)]={0};write_late_pixels(late.backing,poison,sizeof(poison),late.offset);
 late.fence=kernel_fence_create(late.source);assert(kernel_fence_status(late.fence)==0);pthread_t thread;
 int64_t start=fence_test_ns();assert(pthread_create(&thread,NULL,late_pixel_signal_main,&late)==0);
 AParcel *in=NULL;assert(AIBinder_prepareTransaction(client,&in)==0);write_frame_with_fence(in,handle,0,1,late.fence);AParcel *out=call(client,5,&in);read_cpu_present_results(out);AParcel_delete(out);
 int64_t elapsed=fence_test_ns()-start;int status=kernel_fence_status(late.fence);assert(pthread_join(thread,NULL)==0);assert(status==1&&elapsed>=20000000LL&&elapsed<2000000000LL);
 close(late.fence);kernel_fence_source_close(late.source);
 printf("GUEST_COMPOSER_FENCED_PIXEL_PRODUCER_OK actual_target_and_present=yes buffer_poisoned_before_submit=yes original_shader_pixels_restored_before_real_signal=yes command_wait_ns=%lld fresh_original_mapper_consumer_required=yes desktop_verified=no\n",(long long)elapsed);
}
