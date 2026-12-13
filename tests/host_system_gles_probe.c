/* Development host EGL query/pixel test only. No guest GPU passthrough claim. */
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
int main(void){
 EGLDisplay display=eglGetDisplay(EGL_DEFAULT_DISPLAY);EGLContext context=EGL_NO_CONTEXT;EGLSurface surface=EGL_NO_SURFACE;int result=1;
 if(display==EGL_NO_DISPLAY||!eglInitialize(display,NULL,NULL)){fprintf(stderr,"HOST_EGL_INIT_FAILED error=0x%x uid=%d\n",eglGetError(),getuid());return 2;}
 EGLint attributes[]={EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES2_BIT,EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,EGL_NONE},count=0;EGLConfig config;
 if(!eglChooseConfig(display,attributes,&config,1,&count)||count<1)goto done;
 EGLint version[]={EGL_CONTEXT_CLIENT_VERSION,2,EGL_NONE};context=eglCreateContext(display,config,EGL_NO_CONTEXT,version);if(context==EGL_NO_CONTEXT)goto done;
 EGLint dimensions[]={EGL_WIDTH,2,EGL_HEIGHT,2,EGL_NONE};surface=eglCreatePbufferSurface(display,config,dimensions);if(surface==EGL_NO_SURFACE||!eglMakeCurrent(display,surface,surface,context))goto done;
 glViewport(0,0,2,2);glClearColor(.25f,.5f,.75f,1);glClear(GL_COLOR_BUFFER_BIT);unsigned char pixels[16]={0};glReadPixels(0,0,2,2,GL_RGBA,GL_UNSIGNED_BYTE,pixels);if(glGetError()!=GL_NO_ERROR)goto done;
 for(unsigned i=0;i<16;i++){int expected=(int[]){64,128,191,255}[i%4];if(abs((int)pixels[i]-expected)>2)goto done;}
 printf("HOST_SYSTEM_GLES_PIXEL_OK uid=%d vendor=%s renderer=%s version=%s pbuffer_readback=yes guest_GPU_passthrough=no App_UID_acceptance=no\n",getuid(),glGetString(GL_VENDOR),glGetString(GL_RENDERER),glGetString(GL_VERSION));result=0;
done:
 eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);if(surface!=EGL_NO_SURFACE)eglDestroySurface(display,surface);if(context!=EGL_NO_CONTEXT)eglDestroyContext(display,context);eglTerminate(display);eglReleaseThread();return result;
}
