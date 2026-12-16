/* Render through an original Android hardware buffer, not just a pbuffer. */
 void *window=dlopen("libnativewindow.so",RTLD_NOW|RTLD_LOCAL);assert(window);
 __typeof__(&AHardwareBuffer_allocate) ahb_allocate=(__typeof__(&AHardwareBuffer_allocate))dlsym(window,"AHardwareBuffer_allocate");
 __typeof__(&AHardwareBuffer_describe) ahb_describe=(__typeof__(&AHardwareBuffer_describe))dlsym(window,"AHardwareBuffer_describe");
 __typeof__(&AHardwareBuffer_lock) ahb_lock=(__typeof__(&AHardwareBuffer_lock))dlsym(window,"AHardwareBuffer_lock");
 __typeof__(&AHardwareBuffer_unlock) ahb_unlock=(__typeof__(&AHardwareBuffer_unlock))dlsym(window,"AHardwareBuffer_unlock");
 __typeof__(&AHardwareBuffer_release) ahb_release=(__typeof__(&AHardwareBuffer_release))dlsym(window,"AHardwareBuffer_release");
 assert(ahb_allocate&&ahb_describe&&ahb_lock&&ahb_unlock&&ahb_release);
 PFNEGLGETNATIVECLIENTBUFFERANDROIDPROC native_buffer=(PFNEGLGETNATIVECLIENTBUFFERANDROIDPROC)p_eglGetProcAddress("eglGetNativeClientBufferANDROID");
 PFNEGLCREATEIMAGEKHRPROC create_image=(PFNEGLCREATEIMAGEKHRPROC)p_eglGetProcAddress("eglCreateImageKHR");
 PFNEGLDESTROYIMAGEKHRPROC destroy_image=(PFNEGLDESTROYIMAGEKHRPROC)p_eglGetProcAddress("eglDestroyImageKHR");
 PFNGLEGLIMAGETARGETTEXTURE2DOESPROC target=(PFNGLEGLIMAGETARGETTEXTURE2DOESPROC)p_eglGetProcAddress("glEGLImageTargetTexture2DOES");
 assert(native_buffer&&create_image&&destroy_image&&target);
 GL_FN(glGenTextures);GL_FN(glBindTexture);GL_FN(glTexParameteri);GL_FN(glGenFramebuffers);GL_FN(glBindFramebuffer);GL_FN(glFramebufferTexture2D);GL_FN(glCheckFramebufferStatus);GL_FN(glDeleteFramebuffers);GL_FN(glDeleteTextures);
 const int cpu_display_probe=getenv("KEAL_VM_TEST_CPU_PIXELS")!=NULL;
 const unsigned image_width=cpu_display_probe?480:16,image_height=cpu_display_probe?800:16;
 AHardwareBuffer_Desc ahb_desc={.width=image_width,.height=image_height,.layers=1,.format=AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM,.usage=AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN|AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE|AHARDWAREBUFFER_USAGE_GPU_COLOR_OUTPUT};AHardwareBuffer *ahb=NULL;
 int ahb_result=ahb_allocate(&ahb_desc,&ahb);if(ahb_result){fprintf(stderr,"GUEST_GRAPHICS_IMAGE_AHB_ALLOC_FAILED result=%d\n",ahb_result);return 7;}
 EGLClientBuffer client_buffer=native_buffer(ahb);assert(client_buffer);
 EGLint image_attrs[]={EGL_IMAGE_PRESERVED_KHR,EGL_TRUE,EGL_NONE};EGLImageKHR image=create_image(display,EGL_NO_CONTEXT,EGL_NATIVE_BUFFER_ANDROID,client_buffer,image_attrs);
 if(image==EGL_NO_IMAGE_KHR){fprintf(stderr,"GUEST_GRAPHICS_IMAGE_IMPORT_FAILED egl_error=0x%x\n",p_eglGetError());return 8;}
 GLuint texture,framebuffer;p_glGenTextures(1,&texture);p_glBindTexture(GL_TEXTURE_2D,texture);p_glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);p_glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
 target(GL_TEXTURE_2D,(GLeglImageOES)image);assert(p_glGetError()==GL_NO_ERROR);p_glGenFramebuffers(1,&framebuffer);p_glBindFramebuffer(GL_FRAMEBUFFER,framebuffer);p_glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,texture,0);assert(p_glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE);
 p_glViewport(0,0,image_width,image_height);p_glClearColor(0,1,0,1);p_glClear(GL_COLOR_BUFFER_BIT);p_glDrawArrays(GL_TRIANGLES,0,3);p_glFinish();assert(p_glGetError()==GL_NO_ERROR);
 p_glBindFramebuffer(GL_FRAMEBUFFER,0);p_glDeleteFramebuffers(1,&framebuffer);p_glDeleteTextures(1,&texture);assert(destroy_image(display,image));
 ahb_describe(ahb,&ahb_desc);void *ahb_pixels=NULL;assert(ahb_lock(ahb,AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN,-1,NULL,&ahb_pixels)==0);
 const uint8_t *ahb_center=(const uint8_t*)ahb_pixels+((image_height/2)*ahb_desc.stride+image_width/2)*4,*ahb_corner=(const uint8_t*)ahb_pixels+((image_height-2)*ahb_desc.stride+1)*4;
 if(!(ahb_center[0]==255&&ahb_center[1]==0&&ahb_center[2]==0&&ahb_center[3]==255&&ahb_corner[0]==0&&ahb_corner[1]==255&&ahb_corner[2]==0&&ahb_corner[3]==255)){
  fprintf(stderr,"GUEST_GRAPHICS_IMAGE_PIXEL_MISMATCH center=%u,%u,%u,%u corner=%u,%u,%u,%u\n",ahb_center[0],ahb_center[1],ahb_center[2],ahb_center[3],ahb_corner[0],ahb_corner[1],ahb_corner[2],ahb_corner[3]);return 9;
 }
 if(cpu_display_probe){
  assert(ahb_desc.width==image_width&&ahb_desc.height==image_height&&ahb_desc.stride>=image_width);
  char path[4096];assert(snprintf(path,sizeof(path),"%s/producer.rgba",getenv("KEAL_VM_BOOT_LOG_DIR"))<(int)sizeof(path));
  FILE *raw=fopen(path,"wb");assert(raw);
  for(unsigned y=0;y<image_height;y++)assert(fwrite((const uint8_t*)ahb_pixels+y*ahb_desc.stride*4,4,image_width,raw)==image_width);
  assert(!fclose(raw));
 }
 assert(ahb_unlock(ahb,NULL)==0);
#ifdef KEAL_VM_GRAPHICS_PRESENT_CALLBACK
 KEAL_VM_GRAPHICS_PRESENT_CALLBACK(ahb);
#endif
 ahb_release(ahb);
 puts("GUEST_EGLIMAGE_REAL_AHB_SHADER_OK native_buffer=original EGLImage=original GPU_draw=real CPU_readback=red-triangle-green-background host_display=no desktop_verified=no");
