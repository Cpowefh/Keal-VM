#ifndef KEAL_VM_COMPOSER_REMOTE_FIXTURE_H
#define KEAL_VM_COMPOSER_REMOTE_FIXTURE_H
#include <assert.h>
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <unistd.h>
/* Test-only rendezvous, NEVER the real HAL service name. The registered relay
 * hands out a real backend Binder, not fake composer readiness/metadata.
 * Uses only the ORIGINAL guest libbinder_ndk and private guest Binder domain.
 */
#define COMPOSER_RELAY_SERVICE "keal_vm.test.composer-relay"
#define COMPOSER_RELAY_DESCRIPTOR "keal.vm.test.ComposerRelay"
static AIBinder *remote_relay;
static void *remote_ndk;
static void *remote_create(void *arg){return arg;}
static void remote_destroy(void *arg){(void)arg;}
static binder_status_t remote_unused(AIBinder *binder,transaction_code_t code,const AParcel *in,AParcel *out){(void)binder;(void)code;(void)in;(void)out;return STATUS_UNKNOWN_TRANSACTION;}
static void remote_associate(AIBinder *binder,const char *descriptor){AIBinder_Class *klass=AIBinder_Class_define(descriptor,remote_create,remote_destroy,remote_unused);assert(klass&&AIBinder_associateClass(binder,klass));}
static void remote_temporary_stress(void){
 for(int32_t cycle=1;cycle<=32;cycle++){
  AParcel *in=NULL,*out=NULL;assert(AIBinder_prepareTransaction(remote_relay,&in)==0&&AIBinder_transact(remote_relay,3,&in,&out,0)==0);AStatus *status=NULL;assert(AParcel_readStatusHeader(out,&status)==0&&AStatus_isOk(status));AStatus_delete(status);AIBinder *temporary=NULL;assert(AParcel_readStrongBinder(out,&temporary)==0&&temporary&&AIBinder_isRemote(temporary));AParcel_delete(out);remote_associate(temporary,"keal.vm.test.Temporary");
  assert(AIBinder_prepareTransaction(temporary,&in)==0&&AParcel_writeInt32(in,cycle)==0&&AIBinder_transact(temporary,1,&in,&out,0)==0);assert(AParcel_readStatusHeader(out,&status)==0&&AStatus_isOk(status));AStatus_delete(status);int32_t value,pid,serial;assert(AParcel_readInt32(out,&value)==0&&value==cycle*2&&AParcel_readInt32(out,&pid)==0&&pid!=getpid()&&AParcel_readInt32(out,&serial)==0&&serial==cycle);AParcel_delete(out);AIBinder_decStrong(temporary);
  int32_t created=-1,destroyed=-1;
  for(unsigned retry=0;retry<1000;retry++){
   assert(AIBinder_prepareTransaction(remote_relay,&in)==0&&AIBinder_transact(remote_relay,4,&in,&out,0)==0);assert(AParcel_readStatusHeader(out,&status)==0&&AStatus_isOk(status));AStatus_delete(status);assert(AParcel_readInt32(out,&created)==0&&AParcel_readInt32(out,&destroyed)==0);AParcel_delete(out);assert(created==cycle&&destroyed<=created);if(destroyed==cycle)break;usleep(1000);
  }assert(destroyed==cycle);
 }
 puts("GUEST_BINDER_TEMPORARY_REMOTE_LIFETIME_OK real_original_NDK_Binder_objects=32 factory_retains_none=yes real_remote_calls=yes each_original_destructor_observed=yes test_service_only=yes desktop_verified=no");
}
static AIBinder *remote_composer_acquire(void){
 remote_ndk=dlopen("libbinder_ndk.so",RTLD_NOW|RTLD_LOCAL);assert(remote_ndk);
 bool (*threads)(uint32_t)=(void*)dlsym(remote_ndk,"ABinderProcess_setThreadPoolMaxThreadCount");void (*start)(void)=(void*)dlsym(remote_ndk,"ABinderProcess_startThreadPool");AIBinder *(*lookup)(const char*)=(void*)dlsym(remote_ndk,"AServiceManager_checkService");assert(threads&&start&&lookup);assert(threads(4));start();
 for(unsigned retry=0;retry<1000;retry++){remote_relay=lookup(COMPOSER_RELAY_SERVICE);if(remote_relay)break;usleep(5000);}assert(remote_relay&&AIBinder_isRemote(remote_relay));
 AIBinder_Class *klass=AIBinder_Class_define(COMPOSER_RELAY_DESCRIPTOR,remote_create,remote_destroy,remote_unused);assert(klass&&AIBinder_associateClass(remote_relay,klass));
 remote_temporary_stress();
 AParcel *in=NULL,*out=NULL;assert(AIBinder_prepareTransaction(remote_relay,&in)==0&&AIBinder_transact(remote_relay,1,&in,&out,0)==0);AStatus *status=NULL;assert(AParcel_readStatusHeader(out,&status)==0&&AStatus_isOk(status));AStatus_delete(status);AIBinder *binder=NULL;assert(AParcel_readStrongBinder(out,&binder)==0&&binder&&AIBinder_isRemote(binder));AParcel_delete(out);remote_associate(binder,"android.hardware.graphics.composer3.IComposer");
 printf("GUEST_COMPOSER_REMOTE_OBTAINED pid=%d actual_remote_binder=yes relay=private-test-only HAL_registry=no\n",getpid());return binder;
}
static void remote_composer_finished(void){
 /* This real synchronous request also flushes earlier original Binder release
  * commands. Server verifies actual backend closure before reporting success. */
 AParcel *in=NULL,*out=NULL;assert(remote_relay&&AIBinder_prepareTransaction(remote_relay,&in)==0&&AIBinder_transact(remote_relay,2,&in,&out,0)==0);AStatus *status=NULL;assert(AParcel_readStatusHeader(out,&status)==0&&AStatus_isOk(status));AStatus_delete(status);AParcel_delete(out);AIBinder_decStrong(remote_relay);remote_relay=NULL;
}
#endif
