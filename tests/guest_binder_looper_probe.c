/* Actual original libbinder_ndk pool growth, not a manual pthread consumer.
 * Two real synchronous calls wait while a third RELEASE call must be delivered
 * to a newly registered worker. max_threads=2 permits only two spawned workers,
 * in addition to the one actual main looper started by original libbinder. */
#define _GNU_SOURCE 1
#include <android/binder_ibinder.h>
#include <android/binder_parcel.h>
#include <android/binder_status.h>
#include <assert.h>
#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t ready;
static unsigned blocked,released,completed;
static void *create(void *p){return p;}
static void destroy(void *p){(void)p;}
static binder_status_t transact(AIBinder *b,transaction_code_t code,const AParcel *in,AParcel *out){
 (void)b;if(AParcel_getDataPosition(in)!=AParcel_getDataSize(in))return STATUS_BAD_VALUE;
 if(code!=1&&code!=2&&code!=3)return STATUS_UNKNOWN_TRANSACTION;
 pthread_mutex_lock(&lock);int error=0;
 if(code==1){blocked++;printf("ORIGINAL_LOOPER_BLOCKED count=%u\n",blocked);struct timespec until;clock_gettime(CLOCK_MONOTONIC,&until);until.tv_sec+=12;
  while(!released&&!error)error=pthread_cond_timedwait(&ready,&lock,&until);if(!error)completed++;
 }else if(code==2){released++;pthread_cond_broadcast(&ready);}
 int value=code==3?(int)completed:error;pthread_mutex_unlock(&lock);
 AStatus *status=AStatus_newOk();binder_status_t result=AParcel_writeStatusHeader(out,status);AStatus_delete(status);if(!result)result=AParcel_writeInt32(out,value);return result;
}
int main(int argc,char **argv){
 assert(argc==2);setvbuf(stdout,NULL,_IONBF,0);setvbuf(stderr,NULL,_IONBF,0);
 void *ndk=dlopen("libbinder_ndk.so",RTLD_NOW|RTLD_LOCAL);assert(ndk);
 AIBinder_Class *class=AIBinder_Class_define("keal_vm.tests.ILooperPool",create,destroy,transact);assert(class);
 if(!strcmp(argv[1],"server")){
  pthread_condattr_t attr;assert(!pthread_condattr_init(&attr));assert(!pthread_condattr_setclock(&attr,CLOCK_MONOTONIC));assert(!pthread_cond_init(&ready,&attr));assert(!pthread_condattr_destroy(&attr));
  bool (*set)(uint32_t)=(void*)dlsym(ndk,"ABinderProcess_setThreadPoolMaxThreadCount");void (*start)(void)=(void*)dlsym(ndk,"ABinderProcess_startThreadPool");binder_status_t (*add)(AIBinder*,const char*)=(void*)dlsym(ndk,"AServiceManager_addService");assert(set&&start&&add&&set(2));start();
  AIBinder *binder=AIBinder_new(class,NULL);assert(binder&&add(binder,"keal_vm.tests.looper-pool")==0);puts("ORIGINAL_LOOPER_SERVER_READY configured_spawn_max=2 original_pool=yes");for(;;)pause();
 }
 AIBinder *(*get)(const char*)=(void*)dlsym(ndk,"AServiceManager_checkService");assert(get);AIBinder *binder=get("keal_vm.tests.looper-pool");assert(binder&&AIBinder_associateClass(binder,class));
 unsigned code=!strcmp(argv[1],"block")?1:!strcmp(argv[1],"release")?2:3;AParcel *in=NULL,*out=NULL;assert(AIBinder_prepareTransaction(binder,&in)==0&&AIBinder_transact(binder,code,&in,&out,0)==0);
 AStatus *status=NULL;assert(AParcel_readStatusHeader(out,&status)==0&&AStatus_isOk(status));AStatus_delete(status);int32_t value=-1;assert(AParcel_readInt32(out,&value)==0);assert(code==3?value==2:value==0);AParcel_delete(out);AIBinder_decStrong(binder);
 printf("ORIGINAL_LOOPER_CLIENT_OK code=%u value=%d no_manual_worker=yes\n",code,value);return 0;
}
