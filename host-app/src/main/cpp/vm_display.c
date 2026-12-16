/* Host App Surface sink. No guest Binder handle or original guest DSO enters
 * the host linker. Only authenticated, bounds checked CPU frame bytes do. */
#define _GNU_SOURCE 1
#include "vm_display.h"
#include "guest_display_protocol.h"
#include <jni.h>
#ifndef KEAL_VM_HEADLESS_DISPLAY_TEST
#include <android/native_window.h>
#include <android/native_window_jni.h>
#include <EGL/egl.h>
#else
/* Test-only CPU receiver: deliberately CANNOT claim host Surface posts. */
typedef void ANativeWindow;
static void ANativeWindow_acquire(ANativeWindow *w){(void)w;}
static void ANativeWindow_release(ANativeWindow *w){(void)w;}
#endif
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <poll.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stddef.h>
extern int keal_vm_copy_rgba_rows(const unsigned char*,size_t,unsigned char*,size_t,uint32_t,uint32_t,uint32_t);
static pthread_mutex_t display_lock=PTHREAD_MUTEX_INITIALIZER;
static ANativeWindow *window;
static pthread_t reader;
static int running,listener=-1,connection=-1;
static _Atomic int stopping;
static char expected_token[32];
static unsigned char *latest;
static uint32_t latest_width,latest_height;
static uint64_t received,posted,rejected,latest_sequence,frame_generation;
static FILE *journal;
static uint64_t gles_posts,gles_redraws,gles_failures,last_gl_sequence;
/* The EGL window is owned by the caller's render thread. Never hold display_lock
 * over a BufferQueue operation. Count one successful post per new GL sequence;
 * resize/recreation swaps are real but tracked separately. */
JNIEXPORT jint JNICALL Java_keal_vm_GuestRuntime_nativeSwapGuestFrame(JNIEnv *env,jobject self,jlong sequence,jlong generation){
 (void)env;(void)self;
#ifdef KEAL_VM_HEADLESS_DISPLAY_TEST
 (void)sequence;(void)generation;return -ENOTSUP;
#else
 pthread_mutex_lock(&display_lock);
 int current=running&&!stopping&&latest&&generation>0&&(uint64_t)generation==frame_generation&&
             sequence>0&&(uint64_t)sequence<=latest_sequence&&(uint64_t)sequence>=last_gl_sequence;
 pthread_mutex_unlock(&display_lock);
 if(!current)return 0;
 EGLDisplay d=eglGetCurrentDisplay();EGLSurface w=eglGetCurrentSurface(EGL_DRAW);
 int error=0;
 if(d==EGL_NO_DISPLAY||w==EGL_NO_SURFACE)error=EGL_BAD_SURFACE;
 else if(!eglSwapBuffers(d,w)){error=eglGetError();if(error==EGL_SUCCESS)error=EGL_BAD_SURFACE;}
 pthread_mutex_lock(&display_lock);
 int result=0;
 if(running&&!stopping&&frame_generation==(uint64_t)generation){
  if(error){
   gles_failures++;result=-error;
   if(journal)fprintf(journal,"HOST_GLES_SWAP_FAILED sequence=%lld egl_error=0x%x desktop_verified=no\n",(long long)sequence,error);
  }else if((uint64_t)sequence>last_gl_sequence){
   last_gl_sequence=(uint64_t)sequence;gles_posts++;result=1;
   if(journal&&(gles_posts<=3||gles_posts%120==0))fprintf(journal,"HOST_GLES_WINDOW_SWAP sequence=%lld generation=%lld GLES_posts=%llu Surface_posts=%llu host_scanout_verified=no desktop_verified=no\n",(long long)sequence,(long long)generation,(unsigned long long)gles_posts,(unsigned long long)(posted+gles_posts));
  }else gles_redraws++;
  if(journal&&(error||gles_posts<=3||gles_posts%120==0))fflush(journal);
 }
 pthread_mutex_unlock(&display_lock);return result;
#endif
}
static int draw_frame(ANativeWindow *target,const unsigned char *pixels,uint32_t width,uint32_t height){
 if(!target||!pixels)return ENODEV;
#ifndef KEAL_VM_HEADLESS_DISPLAY_TEST
 int error=ANativeWindow_setBuffersGeometry(target,(int)width,(int)height,WINDOW_FORMAT_RGBA_8888);if(error)return error;
 ANativeWindow_Buffer buffer;error=ANativeWindow_lock(target,&buffer,NULL);if(error)return error;
 int valid=buffer.bits&&buffer.width>=(int)width&&buffer.height>=(int)height&&buffer.stride>=(int)width&&buffer.format==WINDOW_FORMAT_RGBA_8888;
 if(valid)for(uint32_t y=0;y<height;y++)memcpy((unsigned char*)buffer.bits+(size_t)y*buffer.stride*4,pixels+(size_t)y*width*4,(size_t)width*4);
 error=ANativeWindow_unlockAndPost(target);return valid?error:EINVAL;
#else
 (void)width;(void)height;return ENOTSUP;
#endif
}
static int receive_frame(int fd){
 struct vm_display_frame frame;struct iovec iov={&frame,sizeof(frame)};
 union {struct cmsghdr align;unsigned char bytes[CMSG_SPACE(16*sizeof(int))];} control;
 memset(&control,0,sizeof(control));struct msghdr msg={.msg_iov=&iov,.msg_iovlen=1,.msg_control=control.bytes,.msg_controllen=sizeof(control)};
 ssize_t n;do{n=recvmsg(fd,&msg,MSG_CMSG_CLOEXEC);}while(n<0&&errno==EINTR&&!stopping);
 if(n<=0)return -1;
 int fds[16],count=0,error=0;
 for(struct cmsghdr *c=CMSG_FIRSTHDR(&msg);c;c=CMSG_NXTHDR(&msg,c)){
  if(c->cmsg_level!=SOL_SOCKET||c->cmsg_type!=SCM_RIGHTS||c->cmsg_len<CMSG_LEN(0)){error=EPROTO;continue;}
  size_t bytes=c->cmsg_len-CMSG_LEN(0);if(bytes%sizeof(int))error=EPROTO;
  for(size_t i=0;i<bytes/sizeof(int);i++){int value;memcpy(&value,(unsigned char*)CMSG_DATA(c)+i*sizeof(int),sizeof(value));if(count<16)fds[count++]=value;else {close(value);error=EPROTO;}}
 }
 if(n!=sizeof(frame)||(msg.msg_flags&(MSG_TRUNC|MSG_CTRUNC))||count!=1)error=EPROTO;
 if(!error&&(!vm_display_dimensions(&frame)||memcmp(frame.token,expected_token,32)))error=EACCES;
 struct stat st;if(!error&&(fstat(fds[0],&st)||!S_ISREG(st.st_mode)||st.st_uid!=getuid()||st.st_size<0||(uint64_t)st.st_size<frame.offset+frame.bytes))error=EINVAL;
 unsigned char *pixels=NULL;
 if(!error){
  void *mapping=mmap(NULL,(size_t)(frame.offset+frame.bytes),PROT_READ,MAP_SHARED,fds[0],0);
  if(mapping==MAP_FAILED)error=errno;else {
   pixels=malloc((size_t)frame.width*frame.height*4);
   if(!pixels)error=ENOMEM;else error=keal_vm_copy_rgba_rows((unsigned char*)mapping+frame.offset,(size_t)frame.bytes,pixels,(size_t)frame.width*frame.height*4,frame.width,frame.height,frame.stride);
   munmap(mapping,(size_t)(frame.offset+frame.bytes));
  }
 }
 for(int i=0;i<count;i++)close(fds[i]);
 ANativeWindow *target=NULL;
 pthread_mutex_lock(&display_lock);
 if(error){rejected++;if(journal)fprintf(journal,"HOST_DISPLAY_REJECT errno=%d\n",error);}
 else {free(latest);latest=pixels;pixels=NULL;latest_width=frame.width;latest_height=frame.height;received++;latest_sequence=received;target=window;if(target)ANativeWindow_acquire(target);}
 pthread_mutex_unlock(&display_lock);
 /* UI attach/detach is never blocked behind BufferQueue lock/dequeue. */
 int cpu_target=target!=NULL;
 int draw=error?error:cpu_target?draw_frame(target,latest,frame.width,frame.height):0;if(target)ANativeWindow_release(target);
 pthread_mutex_lock(&display_lock);if(!error&&cpu_target&&!draw)posted++;
 if(!error&&journal&&(received<=3||received%120==0))fprintf(journal,"HOST_DISPLAY_FRAME sequence=%llu width=%u height=%u CPU_copy=yes received=%llu Surface_posts=%llu CPU_posts=%llu GLES_posts=%llu CPU_target=%s CPU_draw_status=%d desktop_verified=no\n",(unsigned long long)frame.sequence,frame.width,frame.height,(unsigned long long)received,(unsigned long long)(posted+gles_posts),(unsigned long long)posted,(unsigned long long)gles_posts,cpu_target?"attached":"absent",draw);
 if(journal)fflush(journal);pthread_mutex_unlock(&display_lock);free(pixels);
 /* ack means frame bytes copied, NOT desktop ready or actual panel scanout. */
 int32_t ack=error;ssize_t sent;do{sent=send(fd,&ack,sizeof(ack),MSG_NOSIGNAL);}while(sent<0&&errno==EINTR&&!stopping);
 return error||sent!=sizeof(ack)?-1:0;
}
static void *read_loop(void *unused){
 (void)unused;
 while(!stopping){
  struct pollfd p={.fd=listener,.events=POLLIN};int ready=poll(&p,1,100);if(ready<0&&errno==EINTR)continue;if(ready<=0)continue;
  int fd=accept4(listener,NULL,NULL,SOCK_CLOEXEC);if(fd<0)continue;
  struct ucred peer;socklen_t size=sizeof(peer);if(getsockopt(fd,SOL_SOCKET,SO_PEERCRED,&peer,&size)||peer.uid!=getuid()){close(fd);continue;}
  struct timeval timeout={.tv_sec=2};setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout));setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof(timeout));
  pthread_mutex_lock(&display_lock);connection=fd;pthread_mutex_unlock(&display_lock);
  while(!stopping){struct pollfd input={.fd=fd,.events=POLLIN};int r=poll(&input,1,100);if(r<0&&errno==EINTR)continue;if(r<0)break;if(!r)continue;if(receive_frame(fd))break;}
  pthread_mutex_lock(&display_lock);connection=-1;close(fd);pthread_mutex_unlock(&display_lock);
 }
 return NULL;
}
int vm_display_start(const char *name,const char *token,const char *logs){
 if(!name||!*name||strlen(name)>100||!token||strlen(token)!=32){errno=EINVAL;return -1;}
 pthread_mutex_lock(&display_lock);if(running){pthread_mutex_unlock(&display_lock);errno=EBUSY;return -1;}
 int fd=socket(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0);if(fd<0){pthread_mutex_unlock(&display_lock);return -1;}
 struct sockaddr_un a={.sun_family=AF_UNIX};a.sun_path[0]=0;memcpy(a.sun_path+1,name,strlen(name));
 if(bind(fd,(struct sockaddr*)&a,(socklen_t)(offsetof(struct sockaddr_un,sun_path)+1+strlen(name)))||listen(fd,2)){int e=errno;close(fd);pthread_mutex_unlock(&display_lock);errno=e;return -1;}
 char path[4096];snprintf(path,sizeof(path),"%s/display_bridge.log",logs);journal=fopen(path,"wx");if(!journal){close(fd);pthread_mutex_unlock(&display_lock);return -1;}
 free(latest);latest=NULL;latest_width=latest_height=0;received=posted=rejected=latest_sequence=0;gles_posts=gles_redraws=gles_failures=last_gl_sequence=0;frame_generation++;memcpy(expected_token,token,32);listener=fd;stopping=0;running=1;
 int e=pthread_create(&reader,NULL,read_loop,NULL);if(e){running=0;close(fd);listener=-1;fclose(journal);journal=NULL;pthread_mutex_unlock(&display_lock);errno=e;return -1;}
 fprintf(journal,"HOST_DISPLAY_LISTEN real_uid=%u peer_uid_and_session_token_required=yes no_guest_Binder_on_host=yes desktop_verified=no\n",getuid());fflush(journal);pthread_mutex_unlock(&display_lock);return 0;
}
void vm_display_stop(void){
 pthread_mutex_lock(&display_lock);if(!running){pthread_mutex_unlock(&display_lock);return;}stopping=1;if(connection>=0)shutdown(connection,SHUT_RDWR);pthread_mutex_unlock(&display_lock);
 pthread_join(reader,NULL);pthread_mutex_lock(&display_lock);close(listener);listener=-1;running=0;if(journal){fprintf(journal,"HOST_DISPLAY_CLOSED received=%llu Surface_posts=%llu rejected=%llu CPU_posts=%llu GLES_posts=%llu GLES_redraws=%llu GLES_swap_failures=%llu host_scanout_verified=no desktop_verified=no\n",(unsigned long long)received,(unsigned long long)(posted+gles_posts),(unsigned long long)rejected,(unsigned long long)posted,(unsigned long long)gles_posts,(unsigned long long)gles_redraws,(unsigned long long)gles_failures);fclose(journal);journal=NULL;}pthread_mutex_unlock(&display_lock);
}
void vm_display_report(char *out,size_t cap){pthread_mutex_lock(&display_lock);snprintf(out,cap,"真实客体帧=%llu · Surface提交=%llu（CPU %llu / GLES %llu） · 拒绝=%llu · %ux%u · 桌面未验证",(unsigned long long)received,(unsigned long long)(posted+gles_posts),(unsigned long long)posted,(unsigned long long)gles_posts,(unsigned long long)rejected,latest_width,latest_height);pthread_mutex_unlock(&display_lock);}
JNIEXPORT void JNICALL Java_keal_vm_GuestRuntime_nativeSetDisplaySurface(JNIEnv *env,jobject self,jobject surface){
 (void)self;
#ifndef KEAL_VM_HEADLESS_DISPLAY_TEST
 ANativeWindow *next=surface?ANativeWindow_fromSurface(env,surface):NULL;
#else
 (void)env;(void)surface;ANativeWindow *next=NULL;
#endif
 pthread_mutex_lock(&display_lock);ANativeWindow *old=window;window=next;pthread_mutex_unlock(&display_lock);if(old)ANativeWindow_release(old);
}
JNIEXPORT jstring JNICALL Java_keal_vm_GuestRuntime_nativeDisplayStats(JNIEnv *env,jobject self){(void)self;char text[512];vm_display_report(text,sizeof(text));return (*env)->NewStringUTF(env,text);}

/* Bounded snapshot transfer to the host App GLES renderer. The display mutex
 * owns latest through the entire JNI copy, so restart/free cannot race it.
 * Small output returns required size without copying; Java allocates bounded
 * buffers on its GL thread. No guest native pointer escapes across JNI. */
JNIEXPORT jint JNICALL Java_keal_vm_GuestRuntime_nativeCopyDisplayFrame(JNIEnv *env,jobject self,jbyteArray output,jlongArray metadata){
 (void)self;
 if(!output||!metadata||(*env)->GetArrayLength(env,metadata)<4)return -EINVAL;
 jsize capacity=(*env)->GetArrayLength(env,output);jint result=0;
 pthread_mutex_lock(&display_lock);
 if(latest&&latest_width&&latest_height){
  uint64_t size=(uint64_t)latest_width*latest_height*4;
  if(size>VM_DISPLAY_MAX_BYTES||size>INT32_MAX){result=-EOVERFLOW;}
  else {
   jlong info[4]={(jlong)latest_sequence,(jlong)latest_width,(jlong)latest_height,(jlong)frame_generation};
   (*env)->SetLongArrayRegion(env,metadata,0,4,info);
   if(!(*env)->ExceptionCheck(env)){
    result=(jint)size;
    if(capacity>=result)(*env)->SetByteArrayRegion(env,output,0,result,(const jbyte*)latest);
   }
  }
 }
 pthread_mutex_unlock(&display_lock);return result;
}

/* JNI direct-buffer ownership is confined to this call. Java holds a strong
 * reference on its GL thread; no pointer is retained or passed to the guest.
 * Returns required bytes on resize, zero on unchanged/absent, negative errno
 * on invalid input. No partial pixel writes, including under concurrent swap. */
JNIEXPORT jint JNICALL Java_keal_vm_GuestRuntime_nativeCopyDisplayFrameDirect(JNIEnv *env,jobject self,jobject output,jlongArray metadata,jlong known_sequence,jlong known_generation){
 (void)self;
 if(!metadata||(*env)->GetArrayLength(env,metadata)<4)return -EINVAL;
 void *destination=NULL;jlong capacity=0;
 if(output){
  capacity=(*env)->GetDirectBufferCapacity(env,output);
  if(capacity<0||capacity>VM_DISPLAY_MAX_BYTES)return -EINVAL;
  destination=(*env)->GetDirectBufferAddress(env,output);
  if(capacity>0&&!destination)return -EINVAL;
 }
 jint result=0;
 pthread_mutex_lock(&display_lock);
 if(latest&&latest_width&&latest_height&&((uint64_t)known_sequence!=latest_sequence||(uint64_t)known_generation!=frame_generation)){
  uint64_t size=(uint64_t)latest_width*latest_height*4;
  if(size>VM_DISPLAY_MAX_BYTES||size>INT32_MAX)result=-EOVERFLOW;
  else {
   jlong info[4]={(jlong)latest_sequence,(jlong)latest_width,(jlong)latest_height,(jlong)frame_generation};
   (*env)->SetLongArrayRegion(env,metadata,0,4,info);
   if(!(*env)->ExceptionCheck(env)){
    result=(jint)size;
    if(destination&&capacity>=result){int error=keal_vm_copy_rgba_rows(latest,(size_t)size,destination,(size_t)capacity,latest_width,latest_height,latest_width);if(error)result=-error;}
   }
  }
 }
 pthread_mutex_unlock(&display_lock);return result;
}
