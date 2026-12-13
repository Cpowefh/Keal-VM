#define _GNU_SOURCE 1
#include <android/binder_ibinder.h>
#include <android/binder_parcel.h>
#include <android/binder_status.h>
#include <assert.h>
#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "guest_composer_aidl.h"
#include "guest_composer_present_codec_fixture.h"
#define SERVICE "keal_vm.test.composer-relay"
struct relay {pthread_mutex_t lock;pthread_cond_t cond;int taken,done;AIBinder *composer;};
static _Atomic unsigned temporary_created,temporary_destroyed;
static AIBinder_Class *temporary_class;
struct temporary {unsigned serial;};
static void temporary_destroy(void *arg){free(arg);atomic_fetch_add(&temporary_destroyed,1);}
static binder_status_t temporary_dispatch(AIBinder *binder,transaction_code_t code,const AParcel *in,AParcel *out){
 int32_t value;if(code!=1)return STATUS_UNKNOWN_TRANSACTION;if(AParcel_readInt32(in,&value)||AParcel_getDataPosition(in)!=AParcel_getDataSize(in)||value<0||value>1000)return STATUS_BAD_VALUE;
 struct temporary *state=AIBinder_getUserData(binder);AStatus *status=AStatus_newOk();binder_status_t result=AParcel_writeStatusHeader(out,status);AStatus_delete(status);if(!result)result=AParcel_writeInt32(out,value*2);if(!result)result=AParcel_writeInt32(out,getpid());if(!result)result=AParcel_writeInt32(out,(int32_t)state->serial);return result;
}
static void *create(void *arg){return arg;}
static void destroy(void *arg){(void)arg;}
static binder_status_t dispatch(AIBinder *binder,transaction_code_t code,const AParcel *in,AParcel *out){
 if(code==5||code==6)return present_codec_fixture_dispatch(binder,code,in,out);
 struct relay *state=AIBinder_getUserData(binder);if(AParcel_getDataPosition(in)!=AParcel_getDataSize(in))return STATUS_BAD_VALUE;
 if(code<1||code>4)return STATUS_UNKNOWN_TRANSACTION;
 pthread_mutex_lock(&state->lock);if((code==1&&state->taken)||(code==2&&(!state->taken||state->done))){pthread_mutex_unlock(&state->lock);return STATUS_INVALID_OPERATION;}
 AStatus *s=AStatus_newOk();binder_status_t result=AParcel_writeStatusHeader(out,s);AStatus_delete(s);
 if(code==1){if(!result)result=AParcel_writeStrongBinder(out,state->composer);if(!result)state->taken=1;}
 else if(code==2&&!result){state->done=1;pthread_cond_signal(&state->cond);}
 else if(code==3&&!result){struct temporary *value=malloc(sizeof(*value));if(!value){pthread_mutex_unlock(&state->lock);return STATUS_NO_MEMORY;}value->serial=atomic_fetch_add(&temporary_created,1)+1;AIBinder *temporary=AIBinder_new(temporary_class,value);assert(temporary);result=AParcel_writeStrongBinder(out,temporary);AIBinder_decStrong(temporary);}
 else if(code==4&&!result){result=AParcel_writeInt32(out,(int32_t)atomic_load(&temporary_created));if(!result)result=AParcel_writeInt32(out,(int32_t)atomic_load(&temporary_destroyed));}
 pthread_mutex_unlock(&state->lock);return result;
}
int main(void){
 setvbuf(stdout,NULL,_IONBF,0);struct relay state={.lock=PTHREAD_MUTEX_INITIALIZER,.cond=PTHREAD_COND_INITIALIZER};
 state.composer=guest_composer_aidl_create_for_test();assert(state.composer);
 void *ndk=dlopen("libbinder_ndk.so",RTLD_NOW|RTLD_LOCAL);assert(ndk);
 bool (*threads)(uint32_t)=(void*)dlsym(ndk,"ABinderProcess_setThreadPoolMaxThreadCount");void (*start)(void)=(void*)dlsym(ndk,"ABinderProcess_startThreadPool");binder_status_t (*add)(AIBinder*,const char*)=(void*)dlsym(ndk,"AServiceManager_addService");assert(threads&&start&&add);assert(threads(4));start();
 temporary_class=AIBinder_Class_define("keal.vm.test.Temporary",create,temporary_destroy,temporary_dispatch);assert(temporary_class);
 AIBinder_Class *klass=AIBinder_Class_define("keal.vm.test.ComposerRelay",create,destroy,dispatch);assert(klass);AIBinder *relay=AIBinder_new(klass,&state);assert(relay&&add(relay,SERVICE)==0);
 printf("GUEST_COMPOSER_REMOTE_SERVER_READY pid=%d relay=%s real_HWC=yes HAL_registry=no stable_version=unclaimed\n",getpid(),SERVICE);
 pthread_mutex_lock(&state.lock);struct timespec deadline;assert(clock_gettime(CLOCK_REALTIME,&deadline)==0);deadline.tv_sec+=60;while(!state.done){int result=pthread_cond_timedwait(&state.cond,&state.lock,&deadline);assert(result==0);}pthread_mutex_unlock(&state.lock);
 AIBinder_decStrong(state.composer);state.composer=NULL;
 /* A real reopen is stronger than treating a client completion marker as proof
  * that all cross-process references/release messages were actually retired. */
 AIBinder *again=NULL;for(unsigned retry=0;retry<5000;retry++){errno=0;again=guest_composer_aidl_create_for_test();if(again)break;assert(errno==EBUSY);usleep(1000);}assert(again);AIBinder_decStrong(again);
 assert(atomic_load(&temporary_created)==32&&atomic_load(&temporary_destroyed)==32);
 puts("GUEST_COMPOSER_REMOTE_SERVER_CLOSED actual_all_remote_backend_refs_retired=yes original_HWC_threads_joined=yes real_reopen_close=yes HAL_registry=no desktop_verified=no");
 AIBinder_decStrong(relay);return 0;
}
