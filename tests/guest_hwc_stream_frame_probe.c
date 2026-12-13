/* Actual GLES shader -> original AHB -> unchanged original HWC set/sendFrame
 * -> original Unix stream (64 original native-handle bytes + SCM_RIGHTS FD)
 * -> fresh exec consumer -> original mapper import and CPU pixel verification.
 * This is a private display-output component, NOT SurfaceFlinger/desktop proof.
 */
#define _GNU_SOURCE 1
#include <errno.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <dirent.h>
#include <android/hardware_buffer.h>
#define main original_hwc_query_main
#include "original_hwc_probe.c"
#undef main
static void send_original_ahb(AHardwareBuffer*);
#define KEAL_VM_GRAPHICS_PRESENT_CALLBACK send_original_ahb
#define main original_graphics_pipeline_main
#include "guest_graphics_probe.c"
#undef main
#undef KEAL_VM_GRAPHICS_PRESENT_CALLBACK
struct native_wire {int32_t version,fds,ints,data[13];};
_Static_assert(sizeof(struct native_wire)==64,"original Redroid native handle wire");
struct hwc_layer {int32_t type;uint32_t hints,flags,padding;const void *handle;uint8_t unused[56];int32_t acquire,release;uint8_t tail[32];};
struct hwc_frame {int32_t retire,padding;uint64_t output0,output1;uint32_t flags,padding2;size_t count;struct hwc_layer layer;};
_Static_assert(sizeof(struct hwc_layer)==120,"pinned original layer stride");
_Static_assert(offsetof(struct hwc_layer,handle)==16,"original buffer handle offset");
_Static_assert(offsetof(struct hwc_frame,layer)==40,"original frame head");
struct hwc_region {size_t count;const void *rects;};
static struct composer *hwc2;static void *(*hwc2_function)(struct composer*,int32_t);
static struct native_wire persistent_wire;
static int control_socket=-1;static pid_t consumer_pid=-1;static struct composer1 *real_hwc;
static void full_read(int fd,void *buffer,size_t size){unsigned char *p=buffer;while(size){ssize_t n=read(fd,p,size);if(n<0&&errno==EINTR)continue;assert(n>0);p+=n;size-=(size_t)n;}}
static unsigned count_entries(const char *path){DIR *d=opendir(path);assert(d);unsigned count=0;struct dirent *entry;while((entry=readdir(d)))if(strcmp(entry->d_name,".")&&strcmp(entry->d_name,".."))count++;closedir(d);return count;}
static int consumer(int control){
 int fd=socket(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0);assert(fd>=0);struct timeval timeout={.tv_sec=10};assert(setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout))==0);
 struct sockaddr_un address={.sun_family=AF_UNIX};strcpy(address.sun_path,"/ipc/hwcomposer.sock");assert(connect(fd,(struct sockaddr*)&address,offsetof(struct sockaddr_un,sun_path)+strlen(address.sun_path)+1)==0);assert(write(control,"R",1)==1);
 struct native_wire wire;full_read(fd,&wire,sizeof(wire));assert(wire.version==12&&wire.fds==1&&wire.ints==8);for(unsigned i=9;i<13;i++)assert(wire.data[i]==0);
 char byte;struct iovec iov={&byte,1};union {struct cmsghdr align;unsigned char bytes[CMSG_SPACE(sizeof(int))];} ancillary;memset(&ancillary,0,sizeof(ancillary));struct msghdr msg={.msg_iov=&iov,.msg_iovlen=1,.msg_control=ancillary.bytes,.msg_controllen=sizeof(ancillary)};
 assert(recvmsg(fd,&msg,MSG_CMSG_CLOEXEC)==1);assert(!(msg.msg_flags&(MSG_CTRUNC|MSG_TRUNC)));struct cmsghdr *cmsg=CMSG_FIRSTHDR(&msg);assert(cmsg&&cmsg->cmsg_level==SOL_SOCKET&&cmsg->cmsg_type==SCM_RIGHTS&&cmsg->cmsg_len==CMSG_LEN(sizeof(int))&&!CMSG_NXTHDR(&msg,cmsg));int actual_fd;memcpy(&actual_fd,CMSG_DATA(cmsg),sizeof(actual_fd));assert(actual_fd>=0);wire.data[0]=actual_fd;
 void *window=dlopen("libnativewindow.so",RTLD_NOW|RTLD_LOCAL);assert(window);
 int (*import)(const AHardwareBuffer_Desc*,const void*,int,AHardwareBuffer**)=(void*)dlsym(window,"AHardwareBuffer_createFromHandle");
 __typeof__(&AHardwareBuffer_lock) lock=(void*)dlsym(window,"AHardwareBuffer_lock");__typeof__(&AHardwareBuffer_unlock) unlock=(void*)dlsym(window,"AHardwareBuffer_unlock");__typeof__(&AHardwareBuffer_release) release=(void*)dlsym(window,"AHardwareBuffer_release");__typeof__(&AHardwareBuffer_describe) describe=(void*)dlsym(window,"AHardwareBuffer_describe");assert(import&&lock&&unlock&&release&&describe);
 AHardwareBuffer_Desc desc={.width=16,.height=16,.layers=1,.format=AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM,.usage=AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN|AHARDWAREBUFFER_USAGE_GPU_COLOR_OUTPUT|AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE,.stride=16};AHardwareBuffer *buffer=NULL;
 /* Original GraphicBuffer method 3 imports a cloned handle; method 2 consumes
  * and native_handle_delete()s it, inappropriate for this bounded stack wire. */
 int result=import(&desc,&wire,3,&buffer);if(result){fprintf(stderr,"HWC_STREAM_ORIGINAL_IMPORT_FAILED result=%d\n",result);return 8;}assert(buffer);close(actual_fd);describe(buffer,&desc);assert(desc.width==16&&desc.height==16&&desc.stride>=16);
 void *mapped=NULL;assert(lock(buffer,AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN,-1,NULL,&mapped)==0);const uint8_t *center=(uint8_t*)mapped+(8*desc.stride+8)*4,*corner=(uint8_t*)mapped+(14*desc.stride+1)*4;
 assert(center[0]==255&&center[1]==0&&center[2]==0&&center[3]==255&&corner[0]==0&&corner[1]==255&&corner[2]==0&&corner[3]==255);
 char output[4096];snprintf(output,sizeof(output),"%s/hwc-consumer-frame.rgba",getenv("KEAL_VM_BOOT_LOG_DIR"));FILE *image=fopen(output,"wb");assert(image);for(unsigned y=0;y<16;y++)assert(fwrite((uint8_t*)mapped+y*desc.stride*4,1,16*4,image)==16*4);assert(fclose(image)==0);
 assert(unlock(buffer,NULL)==0);release(buffer);assert(write(fd,"ACK",3)==3);assert(write(control,"P",1)==1);close(fd);close(control);
 puts("GUEST_HWC_STREAM_FRESH_CONSUMER_PIXEL_OK original_handle=yes real_SCM_RIGHTS=yes original_mapper_import=yes center=red corner=green");return 0;
}
static void send_original_ahb(AHardwareBuffer *buffer){
#ifdef KEAL_VM_COMPOSER_FRAME_CALLBACK
 KEAL_VM_COMPOSER_FRAME_CALLBACK(buffer);return;
#endif
 void *window=dlopen("libnativewindow.so",RTLD_NOW|RTLD_LOCAL);assert(window);const struct native_wire *(*get_handle)(const AHardwareBuffer*)=(void*)dlsym(window,"AHardwareBuffer_getNativeHandle");assert(get_handle);const struct native_wire *handle=get_handle(buffer);if(handle)fprintf(stderr,"HWC_NATIVE_HANDLE_LAYOUT version=%d fds=%d ints=%d total_bytes=%zu\n",handle->version,handle->fds,handle->ints,12+4*(size_t)(handle->fds+handle->ints));assert(handle&&handle->version==12&&handle->fds==1&&handle->ints==8);
 struct native_wire *owned_wire=&persistent_wire;int (*copy_handle)(const void*,void*,size_t)=(void*)dlsym(RTLD_DEFAULT,"guest_redroid_stream_copy_handle");assert(copy_handle&&copy_handle(handle,owned_wire,sizeof(*owned_wire))==0);
 struct hwc_frame frame={.retire=-1,.count=1,.layer={.type=3,.handle=owned_wire,.acquire=-1,.release=-1}};void *frames[]={&frame};
 for(unsigned attempt=0;attempt<100;attempt++){
  if(hwc2){
   int32_t (*target)(struct composer*,uint64_t,const void*,int,int,struct hwc_region)=(void*)hwc2_function(hwc2,23);
   int32_t (*validate)(struct composer*,uint64_t,uint32_t*,uint32_t*)=(void*)hwc2_function(hwc2,43);
   int32_t (*accept)(struct composer*,uint64_t)=(void*)hwc2_function(hwc2,1);
   int32_t (*present)(struct composer*,uint64_t,int*)=(void*)hwc2_function(hwc2,20);assert(target&&validate&&accept&&present);
   struct hwc_region damage={0};assert(target(hwc2,display,owned_wire,-1,0,damage)==0);
   uint32_t types=0,requests=0;int status=validate(hwc2,display,&types,&requests);fprintf(stderr,"HWC2_STREAM_VALIDATE status=%d types=%u requests=%u\n",status,types,requests);assert(status==0||status==5);assert(accept(hwc2,display)==0);
   int fence=-1;assert(present(hwc2,display,&fence)==0);if(fence>=0){struct pollfd p={.fd=fence,.events=POLLIN};assert(poll(&p,1,1000)==1);close(fence);}
  }else{assert(real_hwc->prepare(real_hwc,1,frames)==0);assert(frame.layer.type==3);assert(real_hwc->set(real_hwc,1,frames)==0);}
  struct pollfd ready={.fd=control_socket,.events=POLLIN};int result=poll(&ready,1,5);assert(result>=0);if(result){char ack;full_read(control_socket,&ack,1);assert(ack=='P');return;}
 }
 assert(!"original HWC stream never presented a frame to real consumer");
}
#ifndef KEAL_VM_HWC_FRAME_ENTRY
#define KEAL_VM_HWC_FRAME_ENTRY main
#endif
int KEAL_VM_HWC_FRAME_ENTRY(int argc,char **argv){
 setvbuf(stdout,NULL,_IONBF,0);if(argc>1&&!strcmp(argv[1],"consumer"))return consumer(atoi(argv[2]));
 unsigned baseline_threads=count_entries("/proc/self/task");void *lib=dlopen("/vendor/lib64/hw/hwcomposer.redroid.so",RTLD_NOW|RTLD_LOCAL);assert(lib);struct module *module=dlsym(lib,"HMI");assert(module);struct device *device=NULL;assert(module->methods->open(module,"composer",&device)==0&&device);raw_device=device;real_hwc=(void*)device;
 if(getenv("KEAL_VM_HWC2_FRAME")){
  void *bridge=dlopen("libhwc2on1adapter.so",RTLD_NOW|RTLD_LOCAL);assert(bridge);
  void (*construct)(void*,void*)=(void*)dlsym(bridge,"_ZN7android14HWC2On1AdapterC1EP21hwc_composer_device_1");adapter_destructor=(void*)dlsym(bridge,"_ZN7android14HWC2On1AdapterD1Ev");
  static const unsigned char expected_id[]={0x2e,0xb3,0xa4,0x81,0x44,0xad,0xa9,0xe7,0xbd,0xc8,0xd0,0xe2,0x31,0x81,0x1f,0x90};assert(pinned((void*)construct,expected_id,sizeof(expected_id))&&pinned((void*)adapter_destructor,expected_id,sizeof(expected_id)));
  void *cpp=dlopen("libc++.so",RTLD_NOW|RTLD_LOCAL);assert(cpp);void *(*allocate)(size_t)=(void*)dlsym(cpp,"_Znwm");original_delete=(void*)dlsym(cpp,"_ZdlPv");assert(allocate&&original_delete);device=allocate(0x228);construct(device,raw_device);hwc2=(void*)device;hwc2_function=(void*)hwc2->function;
  int32_t (*callback)(struct composer*,int32_t,void*,void(*)(void))=(void*)hwc2_function(hwc2,21);assert(callback&&callback(hwc2,1,NULL,(void(*)(void))hotplug)==0&&connected==1);
  int32_t (*power)(struct composer*,uint64_t,int32_t)=(void*)hwc2_function(hwc2,41);assert(power&&power(hwc2,display,2)==0);
 }

 int pair[2];assert(socketpair(AF_UNIX,SOCK_STREAM,0,pair)==0);control_socket=pair[0];char number[32],linker[4096];snprintf(number,sizeof(number),"%d",pair[1]);snprintf(linker,sizeof(linker),"%s/libguestlinker.so",getenv("KEAL_VM_NATIVE_DIR"));consumer_pid=fork();assert(consumer_pid>=0);
 if(!consumer_pid){for(int fd=3;fd<1024;fd++)if(fd!=pair[1])syscall(SYS_close,fd);execl(linker,linker,argv[0],"consumer",number,(char*)NULL);_exit(127);}
 close(pair[1]);char ready;full_read(control_socket,&ready,1);assert(ready=='R');
 char *graphics_argv[]={argv[0],"dispatcher",NULL};int result=original_graphics_pipeline_main(2,graphics_argv);assert(result==0);
 int status;assert(waitpid(consumer_pid,&status,0)==consumer_pid&&WIFEXITED(status)&&WEXITSTATUS(status)==0);close(control_socket);
 assert(close_original_device(device)==0);
 /* Driver threads are actually joined; no detach, process kill or exit-only
  * resource reclamation is accepted as successful close. */
 unsigned after_threads=count_entries("/proc/self/task");printf("HWC_STREAM_THREAD_COUNTS before_open=%u after_graphics_and_HWC_close=%u renderer_may_keep_workers=yes\n",baseline_threads,after_threads);
 /* Specific HAL worker joins are verified by the pinned original join path;
  * persistent SwiftShader workers must not be mistaken for HAL threads. */
 if(hwc2)puts("GUEST_HWC2_ORIGINAL_ADAPTER_FRAME_PRESENT_OK client_target=real validate=original accept=original present=original no-fake-fence=yes host_display=no desktop_verified=no");
 puts("GUEST_HWC_REAL_SHADER_STREAM_PRESENT_OK producer=original-GLES+EGLImage+AHB composer=original-HWC1 consumer=fresh-exec original-FD+mapper=real close=real-joined host_display=no SurfaceFlinger_service=no desktop_verified=no");return 0;
}
