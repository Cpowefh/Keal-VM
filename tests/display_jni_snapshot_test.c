/* Production snapshot JNI with bounded mock array handles only; no GPU claim. */
#define _GNU_SOURCE 1
#define KEAL_VM_HEADLESS_DISPLAY_TEST 1
#include <assert.h>
#include <sched.h>
#include "../host-app/src/main/cpp/vm_display.c"
struct array {jsize length;unsigned char bytes[1024];jlong values[4];};
static jsize length(JNIEnv *env,jarray value){(void)env;return ((struct array*)value)->length;}
static void longs(JNIEnv *env,jlongArray value,jsize start,jsize count,const jlong *source){(void)env;struct array *a=(struct array*)value;assert(start==0&&count==4&&a->length>=4);memcpy(a->values,source,4*sizeof(jlong));}
static void bytes(JNIEnv *env,jbyteArray value,jsize start,jsize count,const jbyte *source){(void)env;struct array *a=(struct array*)value;assert(start==0&&count<=a->length&&count<=1024);memcpy(a->bytes,source,count);}
static jboolean exception(JNIEnv *env){(void)env;return JNI_FALSE;}
struct direct {jlong capacity;unsigned char *address;};
static jlong direct_capacity(JNIEnv *env,jobject value){(void)env;return ((struct direct*)value)->capacity;}
static void *direct_address(JNIEnv *env,jobject value){(void)env;return ((struct direct*)value)->address;}
static _Atomic int finished;
static void *writer(void *unused){(void)unused;for(unsigned pass=1;pass<=10000;pass++){pthread_mutex_lock(&display_lock);free(latest);latest_width=pass%2?3:8;latest_height=2;size_t size=latest_width*latest_height*4;latest=malloc(size);assert(latest);memset(latest,pass&255,size);latest_sequence=pass;frame_generation=7;pthread_mutex_unlock(&display_lock);if(pass%32==0)sched_yield();}finished=1;return NULL;}
int main(void){
#ifdef _JAVASOFT_JNI_H_
 struct JNINativeInterface_ table={0};
#else
 struct JNINativeInterface table={0};
#endif
table.GetArrayLength=length;table.SetLongArrayRegion=longs;table.SetByteArrayRegion=bytes;table.ExceptionCheck=exception;table.GetDirectBufferCapacity=direct_capacity;table.GetDirectBufferAddress=direct_address;JNIEnv env=&table;
 struct array out={.length=1024},meta={.length=4};unsigned checks=0;
 assert(Java_keal_vm_GuestRuntime_nativeCopyDisplayFrame(&env,NULL,NULL,(jlongArray)&meta)==-EINVAL);checks++;
 meta.length=3;assert(Java_keal_vm_GuestRuntime_nativeCopyDisplayFrame(&env,NULL,(jbyteArray)&out,(jlongArray)&meta)==-EINVAL);meta.length=4;checks++;
 assert(Java_keal_vm_GuestRuntime_nativeCopyDisplayFrame(&env,NULL,(jbyteArray)&out,(jlongArray)&meta)==0);checks++;
 latest=malloc(24);assert(latest);memset(latest,0x5c,24);latest_width=3;latest_height=2;latest_sequence=99;frame_generation=4;
 out.length=23;memset(out.bytes,0x7f,sizeof(out.bytes));assert(Java_keal_vm_GuestRuntime_nativeCopyDisplayFrame(&env,NULL,(jbyteArray)&out,(jlongArray)&meta)==24&&out.bytes[0]==0x7f&&meta.values[0]==99&&meta.values[3]==4);checks++;
 out.length=24;assert(Java_keal_vm_GuestRuntime_nativeCopyDisplayFrame(&env,NULL,(jbyteArray)&out,(jlongArray)&meta)==24);for(int i=0;i<24;i++)assert(out.bytes[i]==0x5c);assert(out.bytes[24]==0x7f);checks++;
 unsigned char raw[1026];memset(raw,0x7f,sizeof(raw));struct direct direct={23,raw+1};
 assert(Java_keal_vm_GuestRuntime_nativeCopyDisplayFrameDirect(&env,NULL,(jobject)&direct,NULL,0,0)==-EINVAL);checks++;
 assert(Java_keal_vm_GuestRuntime_nativeCopyDisplayFrameDirect(&env,NULL,NULL,(jlongArray)&meta,0,0)==24);checks++;
 assert(Java_keal_vm_GuestRuntime_nativeCopyDisplayFrameDirect(&env,NULL,(jobject)&direct,(jlongArray)&meta,0,0)==24);for(unsigned i=0;i<sizeof(raw);i++)assert(raw[i]==0x7f);checks++;
 direct.capacity=-1;assert(Java_keal_vm_GuestRuntime_nativeCopyDisplayFrameDirect(&env,NULL,(jobject)&direct,(jlongArray)&meta,0,0)==-EINVAL);checks++;
 direct.capacity=64*1024*1024LL+1;assert(Java_keal_vm_GuestRuntime_nativeCopyDisplayFrameDirect(&env,NULL,(jobject)&direct,(jlongArray)&meta,0,0)==-EINVAL);checks++;
 direct.capacity=24;direct.address=NULL;assert(Java_keal_vm_GuestRuntime_nativeCopyDisplayFrameDirect(&env,NULL,(jobject)&direct,(jlongArray)&meta,0,0)==-EINVAL);checks++;
 direct.address=raw+1;assert(Java_keal_vm_GuestRuntime_nativeCopyDisplayFrameDirect(&env,NULL,(jobject)&direct,(jlongArray)&meta,0,0)==24);for(unsigned i=1;i<=24;i++)assert(raw[i]==0x5c);assert(raw[0]==0x7f&&raw[25]==0x7f);checks++;
 memset(raw,0x7f,sizeof(raw));assert(!Java_keal_vm_GuestRuntime_nativeCopyDisplayFrameDirect(&env,NULL,(jobject)&direct,(jlongArray)&meta,99,4));for(unsigned i=0;i<sizeof(raw);i++)assert(raw[i]==0x7f);checks++;
 assert(Java_keal_vm_GuestRuntime_nativeCopyDisplayFrameDirect(&env,NULL,(jobject)&direct,(jlongArray)&meta,99,3)==24);checks++;
 pthread_t thread;assert(!pthread_create(&thread,NULL,writer,NULL));out.length=1024;direct.capacity=1024;
 while(!finished){int n=Java_keal_vm_GuestRuntime_nativeCopyDisplayFrame(&env,NULL,(jbyteArray)&out,(jlongArray)&meta);assert(n>0&&n==meta.values[1]*meta.values[2]*4);for(int i=1;i<n;i++)assert(out.bytes[i]==out.bytes[0]);checks++;
 n=Java_keal_vm_GuestRuntime_nativeCopyDisplayFrameDirect(&env,NULL,(jobject)&direct,(jlongArray)&meta,0,0);assert(n>0&&n==meta.values[1]*meta.values[2]*4);for(int i=1;i<n;i++)assert(raw[1+i]==raw[1]);assert(raw[0]==0x7f&&raw[1025]==0x7f);checks++;
 }
 assert(!pthread_join(thread,NULL));free(latest);latest=NULL;latest_width=latest_height=0;
 printf("DISPLAY_JNI_SNAPSHOT_OK checks=%u concurrent_replacements=10000 null_short_exact_bounds=yes required_size_no_partial_copy=yes metadata_pixels_atomic=yes generation_copied=yes direct_null_short_invalid_exact_unchanged_generation_concurrent=yes GPU_verified=no App_UID_verified=no\n",checks);return 0;
}
