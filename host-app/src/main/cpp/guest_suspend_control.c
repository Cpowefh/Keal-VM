/* Real private no-kernel-suspend service, not privileged SystemSuspend.
 * It supports bounded genuine wakeup subscriptions with Binder death cleanup.
 * No suspend ever occurs, hence no wakeup event can truthfully be emitted.
 * Kernel autosuspend/forceSuspend return false; unavailable kernel statistics
 * and disconnected logical-wakelock notifications explicitly fail. No host
 * Binder/power sysfs/device is opened and no stable version/hash is invented. */
#define _GNU_SOURCE 1
#include <android/binder_ibinder.h>
#include <android/binder_parcel.h>
#include <android/binder_status.h>
#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#define MAX_SUBSCRIPTIONS 64u
struct subscription { _Atomic unsigned refs;AIBinder *callback;unsigned slot; };
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t drained=PTHREAD_COND_INITIALIZER;
static unsigned linking;
static struct subscription *subscriptions[MAX_SUBSCRIPTIONS];
static AIBinder_DeathRecipient *recipient;
static AIBinder_Class *callback_class;
static _Atomic unsigned cookies;
static uint64_t registrations,duplicates,rejections,deaths,unlinks,enable_requests,force_requests,unsupported_queries;
static bool closing;
static void *create(void *arg){return arg;}
static void destroy(void *arg){(void)arg;}
static binder_status_t unused(AIBinder *b,transaction_code_t code,const AParcel *in,AParcel *out){(void)b;(void)code;(void)in;(void)out;return STATUS_UNKNOWN_TRANSACTION;}
static void release(struct subscription *s){if(atomic_fetch_sub(&s->refs,1)==1){AIBinder_decStrong(s->callback);free(s);atomic_fetch_sub(&cookies,1);}}
static void on_died(void *arg){(void)arg;pthread_mutex_lock(&lock);deaths++;pthread_mutex_unlock(&lock);}
static void on_unlinked(void *arg){
 struct subscription *s=arg;bool removed=false;pthread_mutex_lock(&lock);
 if(subscriptions[s->slot]==s){subscriptions[s->slot]=NULL;removed=true;}unlinks++;pthread_mutex_unlock(&lock);
 if(removed)release(s); /* actual registry reference */
 release(s); /* actual death-link reference; cookie freed only here or later */
}
static bool end(const AParcel *in){return AParcel_getDataPosition(in)==AParcel_getDataSize(in);}
static binder_status_t reply(AParcel *out,int exception){
 AStatus *s=exception?AStatus_fromExceptionCode(exception):AStatus_newOk();if(!s)return STATUS_NO_MEMORY;
 binder_status_t status=AParcel_writeStatusHeader(out,s);AStatus_delete(s);return status;
}
static binder_status_t boolean_reply(AParcel *out,bool value){binder_status_t s=reply(out,0);return s?s:AParcel_writeBool(out,value);}
static bool subscribe(AIBinder *callback){
 /* Remote subscriptions are the supported daemon API. Refuse local lifetimes
  * that have no Binder owner-death notification, rather than pretend linkage. */
 if(!callback||!AIBinder_isRemote(callback)||!AIBinder_associateClass(callback,callback_class))return false;
 struct subscription *s=calloc(1,sizeof(*s));if(!s)return false;atomic_init(&s->refs,1);s->callback=callback;AIBinder_incStrong(callback);atomic_fetch_add(&cookies,1);
 pthread_mutex_lock(&lock);unsigned slot=MAX_SUBSCRIPTIONS;
 if(!closing)for(unsigned i=0;i<MAX_SUBSCRIPTIONS;i++){
  if(subscriptions[i]&&subscriptions[i]->callback==callback){duplicates++;pthread_mutex_unlock(&lock);release(s);return false;}
  if(!subscriptions[i]&&slot==MAX_SUBSCRIPTIONS)slot=i;
 }
 if(slot==MAX_SUBSCRIPTIONS){rejections++;pthread_mutex_unlock(&lock);release(s);return false;}
 s->slot=slot;atomic_fetch_add(&s->refs,2); /* registry + eventual onUnlinked */
 subscriptions[slot]=s;linking++;pthread_mutex_unlock(&lock);
 /* onUnlinked is guaranteed exactly once even for a failed link. The
  * registration reference survives synchronous/asynchronous callback races. */
 binder_status_t status=AIBinder_linkToDeath(callback,recipient,s);
 pthread_mutex_lock(&lock);bool accepted=!status&&!closing&&subscriptions[slot]==s;
 if(accepted)registrations++;else rejections++;
 if(!--linking)pthread_cond_broadcast(&drained);
 pthread_mutex_unlock(&lock);release(s);return accepted;
}
struct name_buffer {char text[256];};
static bool name_allocator(void *arg,int32_t n,char **out){if(n<0||n>256){*out=NULL;return false;}*out=((struct name_buffer*)arg)->text;return true;}
static binder_status_t public_transact(AIBinder *binder,transaction_code_t code,const AParcel *in,AParcel *out){
 (void)binder;if(code==16777215u||code==16777214u)return STATUS_UNKNOWN_TRANSACTION;
 if(code!=1&&code!=2)return STATUS_UNKNOWN_TRANSACTION;
 AIBinder *callback=NULL;binder_status_t result=AParcel_readStrongBinder(in,&callback);
 struct name_buffer name={0};if(!result&&code==2)result=AParcel_readString(in,&name,name_allocator);
 if(result||!end(in)){if(callback)AIBinder_decStrong(callback);return STATUS_BAD_VALUE;}
 if(code==2){
  /* Existing in-process logical wake locks cannot be observed across this
   * daemon boundary. Never claim a subscription that cannot emit its events. */
  if(callback)AIBinder_decStrong(callback);pthread_mutex_lock(&lock);unsupported_queries++;pthread_mutex_unlock(&lock);return boolean_reply(out,false);
 }
 bool accepted=subscribe(callback);if(callback)AIBinder_decStrong(callback);
 fprintf(stderr,"LOGICAL_SUSPEND_WAKEUP_SUBSCRIPTION accepted=%d kernel_suspend_events=none no_fabricated_wakeup=yes\n",accepted);return boolean_reply(out,accepted);
}
static binder_status_t internal_transact(AIBinder *binder,transaction_code_t code,const AParcel *in,AParcel *out){
 (void)binder;
 if(code==16777215u||code==16777214u)return STATUS_UNKNOWN_TRANSACTION;
 if(code==1){
  AIBinder *token=NULL;binder_status_t result=AParcel_readStrongBinder(in,&token);if(token)AIBinder_decStrong(token);if(result||!end(in))return STATUS_BAD_VALUE;
  pthread_mutex_lock(&lock);enable_requests++;pthread_mutex_unlock(&lock);
  fprintf(stderr,"LOGICAL_SUSPEND_ENABLE_AUTOSUSPEND result=false kernel_capability=no host_power=no\n");return boolean_reply(out,false);
 }
 if(code==2){if(!end(in))return STATUS_BAD_VALUE;pthread_mutex_lock(&lock);force_requests++;pthread_mutex_unlock(&lock);fprintf(stderr,"LOGICAL_SUSPEND_FORCE result=false actual_kernel_suspend=no\n");return boolean_reply(out,false);}
 if(code>=3&&code<=6){int32_t filter;if(code==4&&AParcel_readInt32(in,&filter))return STATUS_BAD_VALUE;if(!end(in))return STATUS_BAD_VALUE;pthread_mutex_lock(&lock);unsupported_queries++;pthread_mutex_unlock(&lock);return reply(out,EX_UNSUPPORTED_OPERATION);}
 return STATUS_UNKNOWN_TRANSACTION;
}
static binder_status_t dump(AIBinder *binder,int fd,const char **args,uint32_t count){
 (void)binder;(void)args;if(count||fd<0)return STATUS_BAD_VALUE;
 pthread_mutex_lock(&lock);unsigned active=0;for(unsigned i=0;i<MAX_SUBSCRIPTIONS;i++)if(subscriptions[i])active++;
 int n=dprintf(fd,"LOGICAL_SUSPEND_STATE active=%u cookies=%u registered=%llu duplicate=%llu rejected=%llu deaths=%llu unlinked=%llu enable_requests=%llu force_requests=%llu unsupported_queries=%llu closing=%d kernel_suspend=no wakeups_emitted=0 hardware_stats_claim=no host_power=no\n",active,atomic_load(&cookies),(unsigned long long)registrations,(unsigned long long)duplicates,(unsigned long long)rejections,(unsigned long long)deaths,(unsigned long long)unlinks,(unsigned long long)enable_requests,(unsigned long long)force_requests,(unsigned long long)unsupported_queries,closing);
 pthread_mutex_unlock(&lock);return n<0?STATUS_FAILED_TRANSACTION:STATUS_OK;
}
static void shutdown_subscriptions(void){
 struct subscription *pending[MAX_SUBSCRIPTIONS];unsigned count=0;
 pthread_mutex_lock(&lock);closing=true;
 /* A registration may be between slot reservation and linkToDeath. Never
  * unlink-before-link or delete the recipient underneath that thread. */
 while(linking)pthread_cond_wait(&drained,&lock);
 for(unsigned i=0;i<MAX_SUBSCRIPTIONS;i++)if(subscriptions[i]){struct subscription *s=subscriptions[i];atomic_fetch_add(&s->refs,1);pending[count++]=s;subscriptions[i]=NULL;}
 pthread_mutex_unlock(&lock);
 for(unsigned i=0;i<count;i++){struct subscription *s=pending[i];(void)AIBinder_unlinkToDeath(s->callback,recipient,s);release(s);release(s); /* temporary + detached registry */}
}
int main(void){
 setvbuf(stdout,NULL,_IONBF,0);setvbuf(stderr,NULL,_IONBF,0);
 const char *profile=getenv("KEAL_VM_SUSPEND_CONTROL_PROFILE");if(!profile||strcmp(profile,"logical-no-kernel-v1")){fprintf(stderr,"LOGICAL_SUSPEND_DISABLED\n");return 2;}
 sigset_t signals;sigemptyset(&signals);sigaddset(&signals,SIGTERM);sigaddset(&signals,SIGINT);if(pthread_sigmask(SIG_BLOCK,&signals,NULL))return 3;
 recipient=AIBinder_DeathRecipient_new(on_died);if(!recipient)return 4;AIBinder_DeathRecipient_setOnUnlinked(recipient,on_unlinked);
 callback_class=AIBinder_Class_define("android.system.suspend.ISuspendCallback",create,destroy,unused);
 AIBinder_Class *pub=AIBinder_Class_define("android.system.suspend.ISuspendControlService",create,destroy,public_transact);
 AIBinder_Class *internal=AIBinder_Class_define("android.system.suspend.internal.ISuspendControlServiceInternal",create,destroy,internal_transact);
 if(!pub||!internal||!callback_class)return 5;AIBinder_Class_setOnDump(pub,dump);AIBinder_Class_setOnDump(internal,dump);
 AIBinder *public_binder=AIBinder_new(pub,NULL),*internal_binder=AIBinder_new(internal,NULL);if(!public_binder||!internal_binder)return 6;
 void *ndk=dlopen("libbinder_ndk.so",RTLD_NOW|RTLD_LOCAL);if(!ndk)return 7;
 bool (*threads)(uint32_t)=(void*)dlsym(ndk,"ABinderProcess_setThreadPoolMaxThreadCount");void (*start)(void)=(void*)dlsym(ndk,"ABinderProcess_startThreadPool");binder_status_t (*add)(AIBinder*,const char*)=(void*)dlsym(ndk,"AServiceManager_addService");
 if(!threads||!start||!add||!threads(4))return 8;start();
 binder_status_t status=add(public_binder,"suspend_control");if(!status)status=add(internal_binder,"suspend_control_internal");if(status){fprintf(stderr,"LOGICAL_SUSPEND_REGISTER_FAILED status=%d\n",status);return 9;}
 printf("LOGICAL_SUSPEND_SERVICES_REGISTERED pid=%d uid=%d actual_private_Binder=yes wakeup_subscriptions=real_bounded kernel_autosuspend=false force_suspend=false stable_conformance=unclaimed host_power=no desktop_verified=no\n",getpid(),getuid());
 int signal_number=0;if(sigwait(&signals,&signal_number))return 10;
 shutdown_subscriptions();AIBinder_DeathRecipient_delete(recipient);
 /* Bounded wait for all asynchronous onUnlinked handlers. A timeout is an
  * explicit cleanup failure, not a fabricated successful teardown. */
 for(unsigned i=0;i<2000&&atomic_load(&cookies);i++){struct timespec pause={0,1000000};nanosleep(&pause,NULL);}
 unsigned remaining=atomic_load(&cookies);dump(NULL,STDOUT_FILENO,NULL,0);
 printf("LOGICAL_SUSPEND_SHUTDOWN signal=%d pending_cookies=%u no_kernel_suspend_performed=yes\n",signal_number,remaining);
 /* Anchors deliberately have process lifetime. Do not destroy Binder classes
  * under active worker transactions; OS reclaims the service process itself. */
 return remaining?11:0;
}
