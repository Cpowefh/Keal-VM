/* Test-only producer + Android ImageReader window. Calls the unmodified
 * receiver and EGL swap JNI extracted from the signed host APK. No UI claim. */
#define _GNU_SOURCE 1
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <media/NdkImageReader.h>
#include <android/hardware_buffer.h>
#include <android/native_window.h>
#include <jni.h>
#include <assert.h>
#include <sys/un.h>
#include <sys/socket.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <dlfcn.h>
#include <unistd.h>
#include <stdlib.h>
#include "../host-app/src/main/cpp/guest_display_protocol.h"
static int (*start)(const char*,const char*,const char*);
static void (*stop)(void);
static void (*report)(char*,size_t);
static jint (*swap)(JNIEnv*,jobject,jlong,jlong);
static const char token[]="0123456789abcdef0123456789abcdef";
static void send_frame(int fd,int file,int seq){
 struct vm_display_frame f={.magic=VM_DISPLAY_MAGIC,.version=1,.width=8,.height=8,.stride=8,.format=1,.sequence=seq,.bytes=256};memcpy(f.token,token,32);
 struct iovec iov={&f,sizeof(f)};union{struct cmsghdr align;unsigned char bytes[CMSG_SPACE(sizeof(int))];}buf={0};
 struct msghdr msg={.msg_iov=&iov,.msg_iovlen=1,.msg_control=buf.bytes,.msg_controllen=sizeof(buf)};
 struct cmsghdr *c=CMSG_FIRSTHDR(&msg);c->cmsg_level=SOL_SOCKET;c->cmsg_type=SCM_RIGHTS;c->cmsg_len=CMSG_LEN(sizeof(int));memcpy(CMSG_DATA(c),&file,sizeof(file));
 assert(sendmsg(fd,&msg,0)==sizeof(f));int ack=-1;assert(recv(fd,&ack,sizeof(ack),0)==sizeof(ack)&&ack==0);
}
static void consume(AImageReader *r,int red){
 AImage *image=NULL;for(int i=0;i<200&&!image;i++){media_status_t code=AImageReader_acquireNextImage(r,&image);if(code==AMEDIA_IMGREADER_NO_BUFFER_AVAILABLE){usleep(5000);continue;}assert(code==AMEDIA_OK);}
 assert(image);uint8_t *bytes=NULL;int size=0;assert(AImage_getPlaneData(image,0,&bytes,&size)==AMEDIA_OK&&size>=4);
 assert(bytes[0]==(red?255:0)&&bytes[1]==(red?0:255)&&bytes[2]==0&&bytes[3]==255);AImage_delete(image);
}
int main(int argc,char **argv){
 assert(argc==3);setbuf(stdout,NULL);void *lib=dlopen(argv[1],RTLD_NOW|RTLD_LOCAL);if(!lib){fprintf(stderr,"%s\n",dlerror());return 2;}
 start=dlsym(lib,"vm_display_start");stop=dlsym(lib,"vm_display_stop");report=dlsym(lib,"vm_display_report");swap=dlsym(lib,"Java_keal_vm_GuestRuntime_nativeSwapGuestFrame");assert(start&&stop&&report&&swap);
 char socket_name[72];snprintf(socket_name,sizeof(socket_name),"keal.vm.test.egl.%u",getpid());assert(!start(socket_name,token,argv[2]));
 int fd=socket(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0);assert(fd>=0);struct sockaddr_un addr={.sun_family=AF_UNIX};memcpy(addr.sun_path+1,socket_name,strlen(socket_name));assert(!connect(fd,(struct sockaddr*)&addr,offsetof(struct sockaddr_un,sun_path)+1+strlen(socket_name)));
 char tmp[4096];snprintf(tmp,sizeof(tmp),"%s/frame-XXXXXX",argv[2]);int file=mkstemp(tmp);assert(file>=0&&!unlink(tmp));uint8_t pixels[256];
 for(int i=0;i<256;i+=4){pixels[i]=255;pixels[i+1]=pixels[i+2]=0;pixels[i+3]=255;}assert(write(file,pixels,sizeof(pixels))==sizeof(pixels));send_frame(fd,file,1);
 assert(swap(NULL,NULL,1,1)<0);char text[512];report(text,sizeof(text));assert(strstr(text,"Surface提交=0"));puts("unbound_rejected=yes desktop_verified=no");
 AImageReader *reader=NULL;ANativeWindow *native=NULL;assert(AImageReader_newWithUsage(8,8,AIMAGE_FORMAT_RGBA_8888,AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN,3,&reader)==AMEDIA_OK);
 assert(AImageReader_getWindow(reader,&native)==AMEDIA_OK&&native);
 EGLDisplay d=eglGetDisplay(EGL_DEFAULT_DISPLAY);assert(d!=EGL_NO_DISPLAY&&eglInitialize(d,NULL,NULL));EGLConfig cfg;EGLint count;
 EGLint attrs[]={EGL_SURFACE_TYPE,EGL_WINDOW_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES2_BIT,EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,EGL_NONE};
 assert(eglChooseConfig(d,attrs,&cfg,1,&count)&&count);EGLint ver[]={EGL_CONTEXT_CLIENT_VERSION,2,EGL_NONE};EGLContext ctx=eglCreateContext(d,cfg,EGL_NO_CONTEXT,ver);assert(ctx!=EGL_NO_CONTEXT);
 EGLSurface win=eglCreateWindowSurface(d,cfg,native,NULL);assert(win!=EGL_NO_SURFACE&&eglMakeCurrent(d,win,win,ctx));
 assert(swap(NULL,NULL,1,2)==0&&swap(NULL,NULL,2,1)==0&&swap(NULL,NULL,0,1)==0);
 for(int i=0;i<3;i++){
  int red=i<2;
  if(!red){for(int j=0;j<256;j+=4){pixels[j]=0;pixels[j+1]=255;}assert(pwrite(file,pixels,sizeof(pixels),0)==sizeof(pixels));send_frame(fd,file,2);}
  glClearColor(pixels[0]/255.f,pixels[1]/255.f,0,1);glClear(GL_COLOR_BUFFER_BIT);assert(glGetError()==GL_NO_ERROR);
  assert(swap(NULL,NULL,red?1:2,1)==(i==1?0:1));consume(reader,red);
 }
 assert(swap(NULL,NULL,1,1)==0);close(file);close(fd);stop();assert(swap(NULL,NULL,2,1)==0);report(text,sizeof(text));puts(text);assert(strstr(text,"Surface提交=2")&&strstr(text,"CPU 0 / GLES 2"));
 eglMakeCurrent(d,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);eglDestroySurface(d,win);eglDestroyContext(d,ctx);eglTerminate(d);eglReleaseThread();AImageReader_delete(reader);
 printf("EGL_WINDOW_TEST_OK uid=%d image_reader_pixel_checks=3 new_posts=2 duplicate_redraws=1 stale_not_counted=yes stopped_not_counted=yes test_frames_only=yes App_UID_verified=no desktop_verified=no\n",getuid());return 0;
}
