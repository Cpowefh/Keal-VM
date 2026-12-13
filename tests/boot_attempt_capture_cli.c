/* Execute the production supervisor; deliberately does not turn a blocked boot into PASS. */
#define _GNU_SOURCE 1
#include <jni.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../host-app/src/main/cpp/vm_boot.c"
static const char *get(JNIEnv *env,jstring value,jboolean *copy){(void)env;if(copy)*copy=JNI_FALSE;return (const char*)value;}
static void release(JNIEnv *env,jstring value,const char *text){(void)env;(void)value;(void)text;}
static jstring make(JNIEnv *env,const char *value){(void)env;return (jstring)strdup(value);}
int main(int argc,char **argv){
 if(argc!=4)return 2;struct JNINativeInterface_ f={0};f.GetStringUTFChars=get;f.ReleaseStringUTFChars=release;f.NewStringUTF=make;JNIEnv env=&f;
 Java_keal_vm_GuestRuntime_nativeResetBootCancellation(&env,NULL);
 jstring result=Java_keal_vm_GuestRuntime_nativeBootAttempt(&env,NULL,(jstring)argv[1],(jstring)argv[2],(jstring)argv[3]);
 if(!result)return 3;puts((const char*)result);free((void*)result);return 0;
}
