#include <jni.h>
#include <errno.h>
#include <stdlib.h>

extern int keal_vm_publish_noreplace_rust(const char *source,const char *target);

int keal_vm_publish_noreplace(const char *source,const char *target) {
    if(!source||!target||!*source||!*target)return EINVAL;
    int result=keal_vm_publish_noreplace_rust(source,target);
    return result==0?0:errno;
}

JNIEXPORT jint JNICALL Java_keal_vm_GuestRuntime_nativePublishNoReplace(
        JNIEnv *env,jobject self,jstring source,jstring target) {
    (void)self;
    if(!source||!target)return EINVAL;
    const char *s=(*env)->GetStringUTFChars(env,source,NULL);if(!s)return ENOMEM;
    const char *t=(*env)->GetStringUTFChars(env,target,NULL);
    if(!t){(*env)->ReleaseStringUTFChars(env,source,s);return ENOMEM;}
    int error=keal_vm_publish_noreplace(s,t);
    (*env)->ReleaseStringUTFChars(env,target,t);(*env)->ReleaseStringUTFChars(env,source,s);
    return error;
}
