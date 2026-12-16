/* Fixture writers are never linked into production; actual JNI snapshot code is. */
#define _GNU_SOURCE 1
#define KEAL_VM_HEADLESS_DISPLAY_TEST 1
#include <assert.h>
#include "../host-app/src/main/cpp/vm_display.c"
JNIEXPORT void JNICALL Java_keal_vm_DisplayDirectJniTest_fixture(JNIEnv *env,jclass cls,jint width,jint height,jint value,jlong sequence,jlong generation){
 (void)env;(void)cls;assert(width>0&&width<=4096&&height>0&&height<=4096);size_t bytes=(size_t)width*height*4;
 unsigned char *frame=malloc(bytes);assert(frame);memset(frame,value,bytes);
 pthread_mutex_lock(&display_lock);free(latest);latest=frame;latest_width=width;latest_height=height;latest_sequence=sequence;frame_generation=generation;pthread_mutex_unlock(&display_lock);
}
JNIEXPORT void JNICALL Java_keal_vm_DisplayDirectJniTest_reset(JNIEnv *env,jclass cls){
 (void)env;(void)cls;pthread_mutex_lock(&display_lock);free(latest);latest=NULL;latest_width=latest_height=0;pthread_mutex_unlock(&display_lock);
}

/* Only start/stop the production receiver. No synthetic frame setter is
 * involved in DisplayCpuPixelsTest. The Java reader uses the shipped JNI. */
JNIEXPORT jint JNICALL Java_keal_vm_DisplayCpuPixelsTest_start(JNIEnv *env,jclass cls,jstring logs){
 (void)cls;const char *path=(*env)->GetStringUTFChars(env,logs,NULL);if(!path)return -1;
 int result=vm_display_start(getenv("KEAL_VM_DISPLAY_SOCKET"),getenv("KEAL_VM_DISPLAY_TOKEN"),path);
 (*env)->ReleaseStringUTFChars(env,logs,path);return result;
}
JNIEXPORT void JNICALL Java_keal_vm_DisplayCpuPixelsTest_stop(JNIEnv *env,jclass cls){(void)env;(void)cls;vm_display_stop();}
