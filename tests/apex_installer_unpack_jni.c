#include <jni.h>
#include <stdatomic.h>
#include <errno.h>
_Atomic int keal_vm_boot_cancel=0;
extern int boot_unpack_archive(const char *,const char *);
JNIEXPORT jint JNICALL Java_keal_vm_ApexInstallerProbe_nativeUnpack(JNIEnv *env,jclass owner,jstring archive,jstring destination){
 (void)owner;if(!archive||!destination)return -1;
 const char *a=(*env)->GetStringUTFChars(env,archive,NULL);if(!a)return -1;
 const char *d=(*env)->GetStringUTFChars(env,destination,NULL);if(!d){(*env)->ReleaseStringUTFChars(env,archive,a);return -1;}
 int result=boot_unpack_archive(a,d);int saved=errno;
 (*env)->ReleaseStringUTFChars(env,destination,d);(*env)->ReleaseStringUTFChars(env,archive,a);errno=saved;return result;
}
