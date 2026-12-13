/* Host JNI shim drives the production launcher; its child is real guest app_process. */
#define _GNU_SOURCE 1
#include <assert.h>
#include <jni.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../host-app/src/main/cpp/vm_boot.c"
static const char *get(JNIEnv *env,jstring value,jboolean *copy){(void)env;if(copy)*copy=JNI_FALSE;return (const char*)value;}
static void release(JNIEnv *env,jstring value,const char *text){(void)env;(void)value;(void)text;}
static jstring make(JNIEnv *env,const char *value){(void)env;return (jstring)strdup(value);}
int main(int argc,char **argv){
 assert(argc==4);struct JNINativeInterface_ f={0};f.GetStringUTFChars=get;f.ReleaseStringUTFChars=release;f.NewStringUTF=make;JNIEnv env=&f;
 jstring result=Java_keal_vm_GuestRuntime_nativeBootAttempt(&env,NULL,(jstring)argv[1],(jstring)argv[2],(jstring)argv[3]);
 assert(result);const char *text=(const char*)result;puts(text);
 assert(strstr(text,"build=20261213-keal-vm-boot-v1"));
 assert(strstr(text,"bootclasspath_jars=44 systemserver_classpath_jars=13"));
 assert(strstr(text,"ANDROID_RUNTIME_NATIVE_REGISTRATION_COMPLETED=OBSERVED"));
 assert(strstr(text,"==> BOOT_ATTEMPT BLOCKED_PRIVATE_BINDER"));
 assert(strstr(text,"full_Android_boot_verified=false"));
 assert(!strstr(text,"BOOT_ATTEMPT PASSED"));
 free((void*)result);puts("PASS: production launcher reaches real full framework registration and stops at host-Binder guard, NEVER asserts SystemServer/Desktop boot success");return 0;
}
