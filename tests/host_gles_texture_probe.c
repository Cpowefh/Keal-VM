/* Uses shader/vertex bytes extracted from the production Kotlin renderer.
 * System EGL texture test under development UID, NOT guest GPU passthrough. */
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <assert.h>
#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static double now(void){struct timespec t;assert(!clock_gettime(CLOCK_MONOTONIC,&t));return t.tv_sec+t.tv_nsec/1e9;}
#include "host_gles_shader_fixture.inc"
static GLuint shader(GLenum type,const char *source){GLuint s=glCreateShader(type);assert(s);glShaderSource(s,1,&source,NULL);glCompileShader(s);GLint ok=0;glGetShaderiv(s,GL_COMPILE_STATUS,&ok);if(!ok){char text[2048];glGetShaderInfoLog(s,sizeof(text),NULL,text);fprintf(stderr,"%s\n",text);}assert(ok);return s;}
int main(void){
 EGLDisplay d=eglGetDisplay(EGL_DEFAULT_DISPLAY);assert(d!=EGL_NO_DISPLAY&&eglInitialize(d,NULL,NULL));EGLConfig c;EGLint n;EGLint a[]={EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES2_BIT,EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,EGL_NONE};assert(eglChooseConfig(d,a,&c,1,&n)&&n);
 EGLint v[]={EGL_CONTEXT_CLIENT_VERSION,2,EGL_NONE},s[]={EGL_WIDTH,8,EGL_HEIGHT,8,EGL_NONE};EGLContext ctx=eglCreateContext(d,c,EGL_NO_CONTEXT,v);EGLSurface surface=eglCreatePbufferSurface(d,c,s);assert(ctx!=EGL_NO_CONTEXT&&surface!=EGL_NO_SURFACE&&eglMakeCurrent(d,surface,surface,ctx));
 GLuint vs=shader(GL_VERTEX_SHADER,production_vertex_shader),fs=shader(GL_FRAGMENT_SHADER,production_fragment_shader);GLuint program=glCreateProgram();glAttachShader(program,vs);glAttachShader(program,fs);glLinkProgram(program);GLint ok;glGetProgramiv(program,GL_LINK_STATUS,&ok);assert(ok);glUseProgram(program);glDeleteShader(vs);glDeleteShader(fs);
 GLuint tex;glGenTextures(1,&tex);glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,tex);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
 /* Input is top row red/green and bottom row blue/white, like guest bytes. */
 unsigned char pixels[]={255,0,0,255,0,255,0,255,0,0,255,255,255,255,255,255};glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,2,2,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels);glUniform1i(glGetUniformLocation(program,"uFrame"),0);
 GLint pos=glGetAttribLocation(program,"aPosition"),uv=glGetAttribLocation(program,"aUv");assert(pos>=0&&uv>=0);glVertexAttribPointer(pos,2,GL_FLOAT,GL_FALSE,16,production_vertices);glVertexAttribPointer(uv,2,GL_FLOAT,GL_FALSE,16,production_vertices+2);glEnableVertexAttribArray(pos);glEnableVertexAttribArray(uv);
 glViewport(0,0,8,8);glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT);glDrawArrays(GL_TRIANGLE_STRIP,0,4);unsigned char output[256];glReadPixels(0,0,8,8,GL_RGBA,GL_UNSIGNED_BYTE,output);assert(glGetError()==GL_NO_ERROR);
 unsigned corners[]={0,7,56,63},expected[]={2,3,0,1};for(unsigned i=0;i<4;i++)for(unsigned j=0;j<4;j++)assert(output[corners[i]*4+j]==pixels[expected[i]*4+j]);
 /* Production reuse path: change bytes without reallocating texture. */
 unsigned char replacement[sizeof(pixels)];for(unsigned i=0;i<sizeof(pixels);i++)replacement[i]=(i%4==3)?255:255-pixels[i];
 glTexSubImage2D(GL_TEXTURE_2D,0,0,0,2,2,GL_RGBA,GL_UNSIGNED_BYTE,replacement);glDrawArrays(GL_TRIANGLE_STRIP,0,4);glReadPixels(0,0,8,8,GL_RGBA,GL_UNSIGNED_BYTE,output);assert(glGetError()==GL_NO_ERROR);
 for(unsigned i=0;i<4;i++)for(unsigned j=0;j<4;j++)assert(output[corners[i]*4+j]==replacement[expected[i]*4+j]);
 glTexSubImage2D(GL_TEXTURE_2D,0,0,0,2,2,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
 /* Restricted 4:2 guest aspect into 8:8 viewport: real black letterbox. */
 glViewport(0,0,8,8);glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT);glViewport(0,2,8,4);glDrawArrays(GL_TRIANGLE_STRIP,0,4);glReadPixels(0,0,8,8,GL_RGBA,GL_UNSIGNED_BYTE,output);assert(glGetError()==GL_NO_ERROR);for(unsigned row=0;row<8;row++)if(row<2||row>=6)for(unsigned x=0;x<8;x++){unsigned i=(row*8+x)*4;assert(output[i]==0&&output[i+1]==0&&output[i+2]==0&&output[i+3]==255);}
 printf("HOST_GLES_TEXTURE_PIXEL_OK uid=%d renderer=%s production_shader_and_vertex_bytes=yes top_down_RGBA_orientation=yes real_letterbox_pixels=yes reused_texture_subimage_pixels=yes CPU_texture_upload=yes guest_GPU_passthrough=no App_UID_acceptance=no\n",getuid(),glGetString(GL_RENDERER));
 /* Offscreen upload+draw throughput, not displayed FPS or guest speed.
  * Both runs include one final completion wait, not glFinish per frame. */
 for(unsigned mode=0;mode<2;mode++){
  unsigned width=mode?1920:480,height=mode?1080:800;size_t count=(size_t)width*height*4;
  unsigned char *frame=malloc(count);assert(frame);memset(frame,0x7b,count);
  glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,frame);glViewport(0,0,8,8);
  for(unsigned i=0;i<20;i++){glTexSubImage2D(GL_TEXTURE_2D,0,0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,frame);glDrawArrays(GL_TRIANGLE_STRIP,0,4);}glFinish();assert(glGetError()==GL_NO_ERROR);
  double start=now();unsigned iterations=120;
  for(unsigned i=0;i<iterations;i++){frame[0]=(unsigned char)i;glTexSubImage2D(GL_TEXTURE_2D,0,0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,frame);glDrawArrays(GL_TRIANGLE_STRIP,0,4);}
  glFinish();double seconds=now()-start;assert(glGetError()==GL_NO_ERROR&&seconds>0);
  printf("HOST_GLES_UPLOAD_BENCH width=%u height=%u iterations=%u elapsed_s=%.6f ms_per_upload_draw=%.3f MiB_per_s=%.2f offscreen_8x8=yes CPU_texture_upload=yes vsync=no displayed_FPS_claim=no guest_performance_claim=no\n",width,height,iterations,seconds,seconds*1000/iterations,count*iterations/seconds/1048576.0);
  free(frame);
 }
 glDeleteTextures(1,&tex);glDeleteProgram(program);eglMakeCurrent(d,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);eglDestroySurface(d,surface);eglDestroyContext(d,ctx);eglTerminate(d);eglReleaseThread();return 0;
}
