/* Original guest EGL/GLES pipeline, real shader draw and pixel readback.
 * Developer test only: a pbuffer is NOT an Android display/desktop. */
#define _GNU_SOURCE 1
#include <android/hardware_buffer.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <EGL/eglext_angle.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>
#include <assert.h>
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define EGL_FN(name) __typeof__(&name) p_##name=(__typeof__(&name))dlsym(egl,#name);assert(p_##name)
#define GL_FN(name) __typeof__(&name) p_##name=(__typeof__(&name))dlsym(gles,#name);assert(p_##name)
int main(int argc,char **argv){
 int dispatcher=argc>1&&!strcmp(argv[1],"dispatcher");
 void *egl=dlopen(dispatcher?"libEGL.so":"libEGL_angle.so",RTLD_NOW|RTLD_LOCAL);
 if(!egl){fprintf(stderr,"GRAPHICS_EGL_LOAD_FAILED %s\n",dlerror());return 2;}
 void *gles=dlopen(dispatcher?"libGLESv2.so":"libGLESv2_angle.so",RTLD_NOW|RTLD_LOCAL);
 if(!gles){fprintf(stderr,"GRAPHICS_GLES_LOAD_FAILED %s\n",dlerror());return 3;}
 EGL_FN(eglGetDisplay);EGL_FN(eglGetProcAddress);EGL_FN(eglInitialize);EGL_FN(eglQueryString);EGL_FN(eglGetError);
 EGL_FN(eglBindAPI);EGL_FN(eglChooseConfig);EGL_FN(eglCreatePbufferSurface);EGL_FN(eglCreateContext);EGL_FN(eglMakeCurrent);EGL_FN(eglSwapBuffers);
 EGL_FN(eglDestroyContext);EGL_FN(eglDestroySurface);EGL_FN(eglTerminate);
 EGLDisplay display;
 if(dispatcher)display=p_eglGetDisplay(EGL_DEFAULT_DISPLAY);
 else{
  PFNEGLGETPLATFORMDISPLAYEXTPROC platform=(PFNEGLGETPLATFORMDISPLAYEXTPROC)p_eglGetProcAddress("eglGetPlatformDisplayEXT");assert(platform);
  EGLint attributes[]={EGL_PLATFORM_ANGLE_TYPE_ANGLE,EGL_PLATFORM_ANGLE_TYPE_VULKAN_ANGLE,EGL_NONE};
  display=platform(EGL_PLATFORM_ANGLE_ANGLE,EGL_DEFAULT_DISPLAY,attributes);
 }
 EGLint major=0,minor=0;
 if(display==EGL_NO_DISPLAY||!p_eglInitialize(display,&major,&minor)){fprintf(stderr,"GRAPHICS_EGL_INITIALIZE_FAILED error=0x%x\n",p_eglGetError());return 4;}
 printf("GUEST_EGL_INITIALIZED pipeline=%s version=%d.%d vendor=%s\n",dispatcher?"original-android-dispatcher":"original-angle",major,minor,p_eglQueryString(display,EGL_VENDOR));fflush(stdout);
 assert(p_eglBindAPI(EGL_OPENGL_ES_API));
 EGLint attrs[]={EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES2_BIT,EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,EGL_NONE};
 EGLConfig config;EGLint count=0;assert(p_eglChooseConfig(display,attrs,&config,1,&count)&&count==1);
 EGLint surface_attrs[]={EGL_WIDTH,64,EGL_HEIGHT,64,EGL_NONE};EGLSurface surface=p_eglCreatePbufferSurface(display,config,surface_attrs);assert(surface!=EGL_NO_SURFACE);
 EGLint context_attrs[]={EGL_CONTEXT_CLIENT_VERSION,2,EGL_NONE};EGLContext context=p_eglCreateContext(display,config,EGL_NO_CONTEXT,context_attrs);assert(context!=EGL_NO_CONTEXT);
 assert(p_eglMakeCurrent(display,surface,surface,context));
 GL_FN(glGetString);GL_FN(glGetError);GL_FN(glViewport);GL_FN(glClearColor);GL_FN(glClear);GL_FN(glCreateShader);GL_FN(glShaderSource);GL_FN(glCompileShader);GL_FN(glGetShaderiv);GL_FN(glGetShaderInfoLog);
 GL_FN(glCreateProgram);GL_FN(glAttachShader);GL_FN(glBindAttribLocation);GL_FN(glLinkProgram);GL_FN(glGetProgramiv);GL_FN(glGetProgramInfoLog);GL_FN(glUseProgram);
 GL_FN(glVertexAttribPointer);GL_FN(glEnableVertexAttribArray);GL_FN(glDrawArrays);GL_FN(glReadPixels);GL_FN(glFinish);GL_FN(glDeleteProgram);GL_FN(glDeleteShader);
 printf("GUEST_GLES_RENDERER vendor=%s renderer=%s version=%s\n",p_glGetString(GL_VENDOR),p_glGetString(GL_RENDERER),p_glGetString(GL_VERSION));fflush(stdout);
 const GLchar *sources[]={"attribute vec2 a_position; void main(){gl_Position=vec4(a_position,0.0,1.0);}","precision mediump float; void main(){gl_FragColor=vec4(1.0,0.0,0.0,1.0);}"};
 GLuint shaders[2];GLenum types[]={GL_VERTEX_SHADER,GL_FRAGMENT_SHADER};
 for(int i=0;i<2;i++){shaders[i]=p_glCreateShader(types[i]);p_glShaderSource(shaders[i],1,&sources[i],NULL);p_glCompileShader(shaders[i]);GLint ok=0;p_glGetShaderiv(shaders[i],GL_COMPILE_STATUS,&ok);if(!ok){char message[4096];p_glGetShaderInfoLog(shaders[i],sizeof(message),NULL,message);fprintf(stderr,"GRAPHICS_SHADER_COMPILE_FAILED %s\n",message);return 5;}}
 GLuint program=p_glCreateProgram();for(int i=0;i<2;i++)p_glAttachShader(program,shaders[i]);p_glBindAttribLocation(program,0,"a_position");p_glLinkProgram(program);
 GLint linked=0;p_glGetProgramiv(program,GL_LINK_STATUS,&linked);if(!linked){char message[4096];p_glGetProgramInfoLog(program,sizeof(message),NULL,message);fprintf(stderr,"GRAPHICS_SHADER_LINK_FAILED %s\n",message);return 6;}
 p_glUseProgram(program);p_glViewport(0,0,64,64);p_glClearColor(0,0,1,1);p_glClear(GL_COLOR_BUFFER_BIT);
 GLfloat vertices[]={-1,-1,1,-1,0,1};p_glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,0,vertices);p_glEnableVertexAttribArray(0);p_glDrawArrays(GL_TRIANGLES,0,3);p_glFinish();
 uint8_t pixels[64*64*4];p_glReadPixels(0,0,64,64,GL_RGBA,GL_UNSIGNED_BYTE,pixels);assert(p_glGetError()==GL_NO_ERROR);
 uint8_t *center=pixels+(32*64+32)*4,*corner=pixels+(62*64+1)*4;
 assert(center[0]==255&&center[1]==0&&center[2]==0&&center[3]==255);
 assert(corner[0]==0&&corner[1]==0&&corner[2]==255&&corner[3]==255);
 const char *logs=getenv("KEAL_VM_BOOT_LOG_DIR");assert(logs);char path[4096];assert(snprintf(path,sizeof(path),"%s/shader-frame.rgba",logs)<(int)sizeof(path));FILE *out=fopen(path,"wb");assert(out);assert(fwrite(pixels,1,sizeof(pixels),out)==sizeof(pixels));assert(fclose(out)==0);
 assert(p_eglSwapBuffers(display,surface));
 #include "guest_graphics_image.inc"
 p_glDeleteProgram(program);for(int i=0;i<2;i++)p_glDeleteShader(shaders[i]);
 assert(p_eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT));assert(p_eglDestroyContext(display,context));assert(p_eglDestroySurface(display,surface));assert(p_eglTerminate(display));
 printf("GUEST_EGL_GLES_SHADER_READBACK_OK pipeline=%s dimensions=64x64 center=255,0,0,255 corner=0,0,255,255 original_ELFs=yes host_display=no desktop_verified=no\n",dispatcher?"original-android-dispatcher":"original-angle");return 0;
}
