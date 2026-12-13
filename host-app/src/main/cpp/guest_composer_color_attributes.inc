/* Owned C HAL compatibility API for the pinned original HWC1.1 heap device.
 * NO ELF/text/GOT/C++ vtable patch. Only replace its caller-owned, writable C
 * getDisplayAttributes function field while original HWC2On1Adapter owns it.
 * Original HWC1.1 does not implement attribute 6 (color transform); it returns
 * success with -EINVAL as a VALUE. Its original adapter also has no valid
 * default (missing attribute -> -1), so returning an API error alone is NOT a
 * repair. This shim explicitly IMPLEMENTS a virtual NATIVE passthrough mode:
 * no color conversion at all, supported by actual unchanged-byte pixel output.
 * Only negative unsupported attribute 6 is replaced with this software API
 * default=0. Positive driver values and real API errors remain untouched.
 * This is NOT a discovered driver/hardware color capability, measured gamut,
 * tone mapper, HDR support or physical display. Those claims are forbidden.
 * Install before original adapter construction; restore after configuration
 * callers quiesce and before its original destructor closes the raw device.
 * Caller guarantees a single backend and no reentrant/fork teardown. */
typedef int (*legacy_attributes_fn)(void*,int,uint32_t,const uint32_t*,int32_t*);
struct color_attr_device {struct device common;void *prepare,*set,*event,*power,*query,*register_procs,*dump,*configs;legacy_attributes_fn attributes;};
_Static_assert(offsetof(struct color_attr_device,attributes)==184,"pinned original HWC1 C API attributes slot");
struct color_attr_state {struct color_attr_device *device;legacy_attributes_fn original;_Atomic uint64_t calls,native_passthrough_defaults;};
static _Atomic(struct color_attr_state*) color_attr_owner;
static int color_attr_correct_unsupported(void *raw,int display,uint32_t config,const uint32_t *attributes,int32_t *values){
 struct color_attr_state *s=atomic_load_explicit(&color_attr_owner,memory_order_acquire);
 if(!s||s->device!=raw||!attributes||!values)return -EINVAL;
 unsigned count=0;while(count<16&&attributes[count])count++;if(count==16)return -EINVAL;
 atomic_fetch_add(&s->calls,1);int error=s->original(raw,display,config,attributes,values);if(error)return error;
 for(unsigned i=0;i<count;i++)if(attributes[i]==6&&values[i]<0){atomic_fetch_add(&s->native_passthrough_defaults,1);values[i]=0; /* explicit software no-conversion API, not driver data */}
 return 0;
}
static int install_color_attributes(struct color_attr_state *state,struct device *raw,const void *module){
 if(!state||!raw||raw->version!=0x01010001u||raw->module!=module)return ENOTSUP;
 struct color_attr_device *one=(void*)raw;Dl_info method,mod;
 if(!one->attributes||!dladdr((void*)one->attributes,&method)||!dladdr(module,&mod)||method.dli_fbase!=mod.dli_fbase)return ENOTSUP;
 state->device=one;state->original=one->attributes;atomic_init(&state->calls,0);atomic_init(&state->native_passthrough_defaults,0);
 struct color_attr_state *expected=NULL;if(!atomic_compare_exchange_strong(&color_attr_owner,&expected,state))return EBUSY;
 one->attributes=color_attr_correct_unsupported;return 0;
}
static int restore_color_attributes(struct color_attr_state *state){
 if(!state||atomic_load(&color_attr_owner)!=state||!state->device||state->device->attributes!=color_attr_correct_unsupported)return EBUSY;
 state->device->attributes=state->original;atomic_store_explicit(&color_attr_owner,NULL,memory_order_release);state->device=NULL;state->original=NULL;return 0;
}
