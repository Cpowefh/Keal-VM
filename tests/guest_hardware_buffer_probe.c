/* Original libnativewindow allocation and real cross-process graphic bytes.
 * Child is a fresh exec (not inherited C++ runtime), native handles use the
 * original AHardwareBuffer Unix-socket send/recv API. No fabricated descriptor. */
#define _GNU_SOURCE 1
#include <android/hardware_buffer.h>
#include <assert.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#define API(name) __typeof__(&name) p_##name=(__typeof__(&name))dlsym(lib,#name);assert(p_##name)
int main(int argc,char **argv){
 void *lib=dlopen("libnativewindow.so",RTLD_NOW|RTLD_LOCAL);assert(lib);
 API(AHardwareBuffer_allocate);API(AHardwareBuffer_describe);API(AHardwareBuffer_lock);API(AHardwareBuffer_unlock);API(AHardwareBuffer_release);API(AHardwareBuffer_sendHandleToUnixSocket);API(AHardwareBuffer_recvHandleFromUnixSocket);
 if(argc>1&&!strcmp(argv[1],"child")){
  int socket=atoi(argv[2]);AHardwareBuffer *buffer=NULL;int result=p_AHardwareBuffer_recvHandleFromUnixSocket(socket,&buffer);
  if(result){fprintf(stderr,"AHB_CHILD_RECV_FAILED result=%d\n",result);return 4;}
  AHardwareBuffer_Desc info={0};p_AHardwareBuffer_describe(buffer,&info);assert(info.width==16&&info.height==16&&info.format==AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM&&info.stride>=16);
  void *mapped=NULL;assert(p_AHardwareBuffer_lock(buffer,AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN|AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN,-1,NULL,&mapped)==0);
  uint8_t *pixel=(uint8_t*)mapped+(7*info.stride+6)*4;assert(pixel[0]==17&&pixel[1]==34&&pixel[2]==51&&pixel[3]==255);
  pixel[0]=221;pixel[1]=153;pixel[2]=85;pixel[3]=255;assert(p_AHardwareBuffer_unlock(buffer,NULL)==0);p_AHardwareBuffer_release(buffer);
  assert(write(socket,"X",1)==1);close(socket);puts("GUEST_AHB_FRESH_CHILD_MODIFIED_REAL_BYTES");return 0;
 }
 AHardwareBuffer_Desc desc={.width=16,.height=16,.layers=1,.format=AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM,.usage=AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN|AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN|AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE|AHARDWAREBUFFER_USAGE_GPU_COLOR_OUTPUT};AHardwareBuffer *buffer=NULL;
 int result=p_AHardwareBuffer_allocate(&desc,&buffer);if(result){fprintf(stderr,"AHB_REAL_ALLOCATE_FAILED result=%d\n",result);return 2;}
 p_AHardwareBuffer_describe(buffer,&desc);assert(desc.stride>=16);void *mapped=NULL;assert(p_AHardwareBuffer_lock(buffer,AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN,-1,NULL,&mapped)==0);
 memset(mapped,0,(size_t)desc.stride*desc.height*4);uint8_t *pixel=(uint8_t*)mapped+(7*desc.stride+6)*4;pixel[0]=17;pixel[1]=34;pixel[2]=51;pixel[3]=255;assert(p_AHardwareBuffer_unlock(buffer,NULL)==0);
 int sockets[2];assert(socketpair(AF_UNIX,SOCK_STREAM,0,sockets)==0);pid_t child=fork();assert(child>=0);
 if(!child){close(sockets[0]);char fd[32],linker[4096];snprintf(fd,sizeof(fd),"%d",sockets[1]);snprintf(linker,sizeof(linker),"%s/libguestlinker.so",getenv("KEAL_VM_NATIVE_DIR"));execl(linker,linker,argv[0],"child",fd,(char*)NULL);_exit(127);}
 close(sockets[1]);assert(p_AHardwareBuffer_sendHandleToUnixSocket(buffer,sockets[0])==0);char ack=0;assert(read(sockets[0],&ack,1)==1&&ack=='X');close(sockets[0]);
 int status;assert(waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==0);
 assert(p_AHardwareBuffer_lock(buffer,AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN,-1,NULL,&mapped)==0);pixel=(uint8_t*)mapped+(7*desc.stride+6)*4;assert(pixel[0]==221&&pixel[1]==153&&pixel[2]==85&&pixel[3]==255);assert(p_AHardwareBuffer_unlock(buffer,NULL)==0);p_AHardwareBuffer_release(buffer);
 puts("GUEST_AHB_REAL_CROSS_PROCESS_OK original_libnativewindow=yes original_mapper_gralloc=yes real_FD_transport=yes child=fresh-exec bytes=221,153,85,255 host_binder=no desktop_verified=no");return 0;
}
