/* Developer-only actual original C++ BpSuspendControlService/Internal.
 * Original factories construct every sp<>/proxy; original Bp methods construct
 * returned binder::Status. No invented vtables or replacement proxy methods.
 * Scalar return ABI pinned by original disassembly: sp=8B, Status=16B with
 * actual original String8 at +8; guards verify no write beyond that layout. */
#define _GNU_SOURCE 1
#include <android/binder_ibinder.h>
#include <android/binder_parcel.h>
#include <android/binder_status.h>
#include <assert.h>
#include <dlfcn.h>
#include <stdint.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <time.h>
struct sp {void *object;};
struct status {int32_t exception,error;void *string8;};
_Static_assert(sizeof(struct status)==16,"original status return ABI");
static _Atomic unsigned wakeup_events;
static void (*string8_destroy)(void*),(*dec_strong)(void*,const void*);
extern void original_suspend_return(void*,void*,void*,uintptr_t,uintptr_t,uintptr_t);
__asm__(".text\n.p2align 2\n.global original_suspend_return\n.type original_suspend_return,%function\noriginal_suspend_return:\nbti c\nmov x16,x0\nmov x8,x1\nmov x0,x2\nmov x1,x3\nmov x2,x4\nmov x3,x5\nbr x16\n");
static void *symbol(void *lib,const char *name){void *f=dlsym(lib,name);if(!f)fprintf(stderr,"MISSING_ORIGINAL_SYMBOL %s\n",name);assert(f);return f;}
static void drop(struct sp *value){if(!value->object)return;const intptr_t *vt=*(const intptr_t**)value->object;intptr_t offset=vt[-3];assert(offset>=0&&offset<=4096);dec_strong((unsigned char*)value->object+offset,value);value->object=NULL;}
static void factory(void *lib,const char *method,struct sp *out,struct sp *arg){assert(!out->object);original_suspend_return(symbol(lib,method),out,arg,0,0,0);assert(out->object);}
static void status_call(void *lib,const char *method,void *object,uintptr_t a,uintptr_t b,uintptr_t c,int expected){
 struct {struct status returned;uint64_t guard;} value;memset(&value,0xa5,sizeof(value));value.guard=0x1122334455667788ull;
 original_suspend_return(symbol(lib,method),&value.returned,object,a,b,c);
 assert(value.guard==0x1122334455667788ull);if(value.returned.exception!=expected)fprintf(stderr,"ORIGINAL_SUSPEND_PROXY_ERROR method=%s exception=%d error=%d\n",method,value.returned.exception,value.returned.error);assert(value.returned.exception==expected);string8_destroy(&value.returned.string8);
}
static void *create(void *p){return p;}
static void destroy(void *p){(void)p;}
static binder_status_t callback(AIBinder *b,transaction_code_t code,const AParcel *in,AParcel *out){(void)b;(void)code;(void)in;(void)out;atomic_fetch_add(&wakeup_events,1);return STATUS_UNKNOWN_TRANSACTION;}
static binder_status_t unused(AIBinder *b,transaction_code_t code,const AParcel *in,AParcel *out){(void)b;(void)code;(void)in;(void)out;return STATUS_UNKNOWN_TRANSACTION;}
static const char *public_factory="_ZN7android6system7suspend22ISuspendControlService11asInterfaceERKNS_2spINS_7IBinderEEE";
static const char *internal_factory="_ZN7android6system7suspend8internal30ISuspendControlServiceInternal11asInterfaceERKNS_2spINS_7IBinderEEE";
static const char *callback_factory="_ZN7android6system7suspend16ISuspendCallback11asInterfaceERKNS_2spINS_7IBinderEEE";
static const char *registration="_ZN7android6system7suspend23BpSuspendControlService16registerCallbackERKNS_2spINS1_16ISuspendCallbackEEEPb";
static const char *force="_ZN7android6system7suspend8internal31BpSuspendControlServiceInternal12forceSuspendEPb";
static const char *enable="_ZN7android6system7suspend8internal31BpSuspendControlServiceInternal17enableAutosuspendERKNS_2spINS_7IBinderEEEPb";
static void to_platform(void *ndk,AIBinder *binder,struct sp *out){original_suspend_return(symbol(ndk,"_Z25AIBinder_toPlatformBinderP8AIBinder"),out,binder,0,0,0);assert(out->object);}
static void raw_error(AIBinder *binder,unsigned code,int mode,int expected){
 AParcel *in=NULL,*out=NULL;assert(AIBinder_prepareTransaction(binder,&in)==0);
 if(mode==1)assert(AParcel_writeInt32(in,1234)==0);
 if(mode==2)assert(AParcel_writeStrongBinder(in,NULL)==0);
 if(mode==3){assert(AParcel_writeStrongBinder(in,NULL)==0);assert(AParcel_writeInt32(in,1234)==0);}
 binder_status_t result=AIBinder_transact(binder,code,&in,&out,0);
 if(expected<0&&expected!=EX_UNSUPPORTED_OPERATION)assert(result==expected);
 else {assert(result==0);AStatus *status=NULL;assert(AParcel_readStatusHeader(out,&status)==0);assert(AStatus_getExceptionCode(status)==expected);AStatus_delete(status);}
 if(in)AParcel_delete(in);if(out)AParcel_delete(out);
}
int main(int argc,char **argv){
 setvbuf(stdout,NULL,_IONBF,0);const char *mode=argc>1?argv[1]:"probe";
 void *ndk=dlopen("libbinder_ndk.so",RTLD_NOW|RTLD_LOCAL);assert(ndk);
 AIBinder *(*get)(const char*)=(void*)symbol(ndk,"AServiceManager_checkService");AIBinder *pub=get("suspend_control"),*internal=get("suspend_control_internal");assert(pub&&internal);
 if(!strcmp(mode,"state")){assert(AIBinder_dump(pub,STDOUT_FILENO,NULL,0)==0);AIBinder_decStrong(pub);AIBinder_decStrong(internal);return 0;}
 bool (*threads)(uint32_t)=(void*)symbol(ndk,"ABinderProcess_setThreadPoolMaxThreadCount");void (*start)(void)=(void*)symbol(ndk,"ABinderProcess_startThreadPool");assert(threads(4));start();
 void *lib=dlopen("android.system.suspend.control-V1-cpp.so",RTLD_NOW|RTLD_LOCAL),*il=dlopen("android.system.suspend.control.internal-cpp.so",RTLD_NOW|RTLD_LOCAL),*utils=dlopen("libutils.so",RTLD_NOW|RTLD_LOCAL);assert(lib&&il&&utils);
 string8_destroy=(void*)symbol(utils,"_ZN7android7String8D1Ev");dec_strong=(void*)symbol(utils,"_ZNK7android7RefBase9decStrongEPKv");
 struct sp pb={0},ib={0},public_proxy={0},internal_proxy={0};to_platform(ndk,pub,&pb);to_platform(ndk,internal,&ib);factory(lib,public_factory,&public_proxy,&pb);factory(il,internal_factory,&internal_proxy,&ib);
 AIBinder_Class *cb_class=AIBinder_Class_define("android.system.suspend.ISuspendCallback",create,destroy,callback);assert(cb_class);
 AIBinder *cb=AIBinder_new(cb_class,NULL);assert(cb);struct sp cb_platform={0},cb_proxy={0};to_platform(ndk,cb,&cb_platform);factory(lib,callback_factory,&cb_proxy,&cb_platform);
 bool accepted=false;status_call(lib,registration,public_proxy.object,(uintptr_t)&cb_proxy,(uintptr_t)&accepted,0,0);assert(accepted);
 if(!strcmp(mode,"hold")){puts("LOGICAL_SUSPEND_CALLBACK_OWNER_READY real_remote_subscription=yes");for(;;)pause();}
 if(!strcmp(mode,"capacity")){
  for(unsigned i=0;i<64;i++){
   AIBinder *next=AIBinder_new(cb_class,NULL);assert(next);struct sp platform={0},interface={0};to_platform(ndk,next,&platform);factory(lib,callback_factory,&interface,&platform);
   bool result=false;status_call(lib,registration,public_proxy.object,(uintptr_t)&interface,(uintptr_t)&result,0,0);assert(result==(i<63));drop(&interface);drop(&platform);AIBinder_decStrong(next);
  }
  assert(AIBinder_dump(pub,STDOUT_FILENO,NULL,0)==0);puts("LOGICAL_SUSPEND_CAPACITY_OK real_subscriptions=64 excess=false original_CPP_proxy=yes");return 0;
 }
 accepted=true;status_call(lib,registration,public_proxy.object,(uintptr_t)&cb_proxy,(uintptr_t)&accepted,0,0);assert(!accepted);
 struct sp null={0};accepted=true;status_call(lib,registration,public_proxy.object,(uintptr_t)&null,(uintptr_t)&accepted,0,0);assert(!accepted);
 for(unsigned i=0;i<32;i++){
  bool value=true;status_call(il,force,internal_proxy.object,(uintptr_t)&value,0,0,0);assert(!value);
  value=true;status_call(il,enable,internal_proxy.object,(uintptr_t)&cb_platform,(uintptr_t)&value,0,0);assert(!value);
  value=true;status_call(il,enable,internal_proxy.object,(uintptr_t)&null,(uintptr_t)&value,0,0);assert(!value);
 }
 AIBinder_Class *ic=AIBinder_Class_define("android.system.suspend.internal.ISuspendControlServiceInternal",create,destroy,unused),*pc=AIBinder_Class_define("android.system.suspend.ISuspendControlService",create,destroy,unused);assert(ic&&pc&&AIBinder_associateClass(internal,ic)&&AIBinder_associateClass(pub,pc));
 for(unsigned code=3;code<=6;code++)raw_error(internal,code,code==4?1:0,EX_UNSUPPORTED_OPERATION);
 raw_error(internal,2,1,STATUS_BAD_VALUE);raw_error(internal,1,3,STATUS_BAD_VALUE);raw_error(pub,1,3,STATUS_BAD_VALUE);raw_error(pub,1,0,STATUS_BAD_VALUE);raw_error(internal,16777215,0,STATUS_UNKNOWN_TRANSACTION);raw_error(internal,16777214,0,STATUS_UNKNOWN_TRANSACTION);
 AParcel *in=NULL,*out=NULL;assert(AIBinder_prepareTransaction(pub,&in)==0);assert(AParcel_writeStrongBinder(in,cb)==0);assert(AParcel_writeString(in,"logical-lock",12)==0);assert(AIBinder_transact(pub,2,&in,&out,0)==0);AStatus *status=NULL;assert(AParcel_readStatusHeader(out,&status)==0&&AStatus_isOk(status));AStatus_delete(status);accepted=true;assert(AParcel_readBool(out,&accepted)==0&&!accepted);AParcel_delete(out);
 assert(atomic_load(&wakeup_events)==0);assert(AIBinder_dump(pub,STDOUT_FILENO,NULL,0)==0);
 drop(&cb_proxy);drop(&cb_platform);AIBinder_decStrong(cb);drop(&public_proxy);drop(&internal_proxy);drop(&pb);drop(&ib);AIBinder_decStrong(pub);AIBinder_decStrong(internal);
 puts("LOGICAL_SUSPEND_ORIGINAL_CPP_PROXY_OK cycles=32 original_factory_sp_and_Status=yes original_registerCallback=yes actual_cross_process_service=yes enableAutosuspend_false=yes forceSuspend_false=yes kernel_stats=UNSUPPORTED malformed_input=BAD_VALUE stable_metadata=UNKNOWN_TRANSACTION fake_wakeup_events=0 host_power=no desktop_verified=no");return 0;
}
