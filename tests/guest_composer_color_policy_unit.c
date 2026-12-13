/* Explicit C HAL response fixtures, never real hardware-capability evidence.
 * Raw C device objects are owned test data. Separate integrations use unchanged
 * original guest driver/adapter, real C++ vectors and original Bp methods. */
#define _GNU_SOURCE 1
#include <assert.h>
#include <dlfcn.h>
#include <errno.h>
#include <math.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
struct device {uint32_t tag,version;void *module;uint64_t reserved[12];int (*close)(void*);};
#include "guest_composer_color_attributes.inc"
#include "guest_composer_colors.inc"
static unsigned cases;
#define CHECK(x) do{cases++;assert(x);}while(0)
static int module_token,raw_status,raw_color=-22;static unsigned raw_calls;
static int attributes(void *raw,int display,uint32_t config,const uint32_t *attrs,int32_t *values){(void)raw;(void)display;(void)config;raw_calls++;if(raw_status)return raw_status;for(unsigned i=0;attrs[i];i++)values[i]=attrs[i]==6?raw_color:100+(int)attrs[i];return 0;}
static void raw_policy(void){
 struct color_attr_device raw={.common={.version=0x01010001u,.module=&module_token},.attributes=attributes};struct color_attr_state state={0},second={0};
 CHECK(install_color_attributes(NULL,&raw.common,&module_token)==ENOTSUP);
 CHECK(install_color_attributes(&state,NULL,&module_token)==ENOTSUP);
 raw.common.version=0x02000000;CHECK(install_color_attributes(&state,&raw.common,&module_token)==ENOTSUP);raw.common.version=0x01010001;
 CHECK(install_color_attributes(&state,&raw.common,&raw)==ENOTSUP);
 raw.attributes=NULL;CHECK(install_color_attributes(&state,&raw.common,&module_token)==ENOTSUP);raw.attributes=attributes;
 CHECK(install_color_attributes(&state,&raw.common,&module_token)==0&&raw.attributes!=attributes);
 struct color_attr_device other={.common={.version=0x01010001u,.module=&module_token},.attributes=attributes};CHECK(install_color_attributes(&second,&other.common,&module_token)==EBUSY&&other.attributes==attributes);
 uint32_t extended[]={1,2,3,4,5,6,0},legacy[]={1,2,3,4,5,0};int32_t values[16]={0};
 CHECK(raw.attributes(&raw,0,0,extended,values)==0&&values[5]==0&&atomic_load(&state.native_passthrough_defaults)==1);
 CHECK(raw.attributes(&raw,0,0,legacy,values)==0&&values[0]==101&&values[4]==105&&atomic_load(&state.calls)==2);
 raw_color=9;CHECK(raw.attributes(&raw,0,0,extended,values)==0&&values[5]==9&&atomic_load(&state.native_passthrough_defaults)==1);
 raw_status=-EIO;CHECK(raw.attributes(&raw,0,0,extended,values)==-EIO&&atomic_load(&state.native_passthrough_defaults)==1);raw_status=0;
 CHECK(raw.attributes(&other,0,0,extended,values)==-EINVAL);
 CHECK(raw.attributes(&raw,0,0,NULL,values)==-EINVAL);CHECK(raw.attributes(&raw,0,0,extended,NULL)==-EINVAL);
 uint32_t unterminated[16];for(unsigned i=0;i<16;i++)unterminated[i]=1;unsigned before=raw_calls;CHECK(raw.attributes(&raw,0,0,unterminated,values)==-EINVAL&&raw_calls==before);
 raw.attributes=attributes;CHECK(restore_color_attributes(&state)==EBUSY);raw.attributes=color_attr_correct_unsupported;
 CHECK(restore_color_attributes(&state)==0&&raw.attributes==attributes&&atomic_load(&color_attr_owner)==NULL);
 CHECK(restore_color_attributes(&state)==EBUSY);
 CHECK(install_color_attributes(&state,&raw.common,&module_token)==0&&atomic_load(&state.calls)==0&&atomic_load(&state.native_passthrough_defaults)==0);CHECK(restore_color_attributes(&state)==0);
}
struct fixture {uint32_t count,actual;int32_t modes[64];int query_error,fill_error,missing_colors,missing_setter,set_error;unsigned queries,sets;uint32_t hdr_count,hdr_actual;int32_t types[64];int hdr_error,hdr_fill_error,missing_hdr,write_nits;float nits[3];};
static int get_colors(void *opaque,uint64_t display,uint32_t *count,int32_t *out){struct fixture *f=opaque;assert(display==44);f->queries++;if(!out){*count=f->count;return f->query_error;}assert(f->actual<=64);memcpy(out,f->modes,f->actual*sizeof(*out));*count=f->actual;return f->fill_error;}
static int set_color(void *opaque,uint64_t display,int32_t mode){struct fixture *f=opaque;assert(display==44&&mode==0);f->sets++;return f->set_error;}
static int get_hdr(void *opaque,uint64_t display,uint32_t *count,int32_t *out,float *max,float *average,float *min){struct fixture *f=opaque;assert(display==44);if(f->write_nits){*max=f->nits[0];*average=f->nits[1];*min=f->nits[2];}if(!out){*count=f->hdr_count;return f->hdr_error;}assert(f->hdr_actual<=64);memcpy(out,f->types,f->hdr_actual*sizeof(*out));*count=f->hdr_actual;return f->hdr_fill_error;}
static void *function(void *opaque,int32_t descriptor){struct fixture *f=opaque;switch(descriptor){case 10:return f->missing_colors?NULL:(void*)get_colors;case 17:return f->missing_hdr?NULL:(void*)get_hdr;case 24:return f->missing_setter?NULL:(void*)set_color;default:assert(0);return NULL;}}
static void reset(struct fixture *f,struct composer_color_source *s){memset(f,0,sizeof(*f));f->count=f->actual=1;*s=(struct composer_color_source){.device=f,.function=function,.display=44};}
int main(void){raw_policy();struct fixture f;struct composer_color_source source;struct composer_color_list modes;struct composer_hdr_result hdr;
 reset(&f,&source);CHECK(read_color_modes(&source,44,&modes)==0&&modes.count==1&&modes.values[0]==0&&source.color_query_calls==2);
 reset(&f,&source);CHECK(read_color_modes(&source,45,&modes)==2&&source.color_query_calls==0);
 reset(&f,&source);f.missing_colors=1;CHECK(read_color_modes(&source,44,&modes)==8);
 reset(&f,&source);f.count=65;CHECK(read_color_modes(&source,44,&modes)==6&&source.color_query_calls==1);
 reset(&f,&source);f.query_error=2;CHECK(read_color_modes(&source,44,&modes)==2);
 reset(&f,&source);f.fill_error=8;CHECK(read_color_modes(&source,44,&modes)==8);
 reset(&f,&source);f.query_error=-22;CHECK(read_color_modes(&source,44,&modes)==6);
 reset(&f,&source);f.actual=2;f.modes[1]=9;CHECK(read_color_modes(&source,44,&modes)==6);
 reset(&f,&source);f.modes[0]=-22;CHECK(read_color_modes(&source,44,&modes)==8&&modes.count==0);
 reset(&f,&source);f.modes[0]=13;CHECK(read_color_modes(&source,44,&modes)==8);
 reset(&f,&source);f.count=f.actual=2;CHECK(read_color_modes(&source,44,&modes)==6);
 reset(&f,&source);f.count=f.actual=0;CHECK(read_color_modes(&source,44,&modes)==0&&modes.count==0&&legacy_render_intent(&source,44,0)==4);
 reset(&f,&source);CHECK(legacy_render_intent(&source,44,0)==0&&f.sets==0);
 reset(&f,&source);f.missing_setter=1;CHECK(legacy_render_intent(&source,44,0)==8);
 reset(&f,&source);CHECK(apply_legacy_color_mode(&source,44,0,0)==0&&f.sets==1&&source.set_color_calls==1);
 for(int intent=1;intent<=3;intent++){reset(&f,&source);CHECK(apply_legacy_color_mode(&source,44,0,intent)==8&&f.sets==0&&f.queries==0);}
 reset(&f,&source);CHECK(apply_legacy_color_mode(&source,45,0,0)==2&&f.sets==0&&f.queries==0);
 reset(&f,&source);CHECK(apply_legacy_color_mode(&source,44,-22,0)==4&&f.sets==0&&f.queries==0);
 reset(&f,&source);CHECK(apply_legacy_color_mode(&source,44,9,0)==4&&f.sets==0);
 reset(&f,&source);CHECK(apply_legacy_color_mode(&source,44,0,-1)==4&&f.sets==0);
 reset(&f,&source);CHECK(apply_legacy_color_mode(&source,44,0,4)==4&&f.sets==0);
 reset(&f,&source);f.missing_setter=1;CHECK(apply_legacy_color_mode(&source,44,0,0)==8&&f.sets==0);
 reset(&f,&source);f.set_error=8;CHECK(apply_legacy_color_mode(&source,44,0,0)==8&&source.set_color_calls==1);
 reset(&f,&source);f.set_error=-22;CHECK(apply_legacy_color_mode(&source,44,0,0)==6&&source.set_color_calls==1);
 reset(&f,&source);CHECK(read_hdr_capabilities(&source,44,&hdr)==0&&hdr.types.count==0&&hdr.max_luminance==0&&hdr.max_average_luminance==0&&hdr.min_luminance==0&&source.hdr_query_calls==2);
 reset(&f,&source);CHECK(read_hdr_capabilities(&source,45,&hdr)==2&&source.hdr_query_calls==0);
 reset(&f,&source);f.missing_hdr=1;CHECK(read_hdr_capabilities(&source,44,&hdr)==8);
 reset(&f,&source);f.hdr_count=65;CHECK(read_hdr_capabilities(&source,44,&hdr)==6&&source.hdr_query_calls==1);
 reset(&f,&source);f.hdr_error=2;CHECK(read_hdr_capabilities(&source,44,&hdr)==2);
 reset(&f,&source);f.hdr_fill_error=8;CHECK(read_hdr_capabilities(&source,44,&hdr)==8);
 reset(&f,&source);f.hdr_actual=1;f.types[0]=2;CHECK(read_hdr_capabilities(&source,44,&hdr)==6);
 reset(&f,&source);f.hdr_count=f.hdr_actual=2;f.types[0]=2;f.types[1]=3;f.write_nits=1;f.nits[0]=1000;f.nits[1]=500;f.nits[2]=0.1f;CHECK(read_hdr_capabilities(&source,44,&hdr)==0&&hdr.types.count==2&&hdr.max_luminance==1000&&hdr.max_average_luminance==500&&hdr.min_luminance==0.1f);
 reset(&f,&source);f.hdr_count=f.hdr_actual=1;f.types[0]=99;CHECK(read_hdr_capabilities(&source,44,&hdr)==8);
 reset(&f,&source);f.hdr_count=f.hdr_actual=2;f.types[0]=f.types[1]=2;CHECK(read_hdr_capabilities(&source,44,&hdr)==6);
 reset(&f,&source);f.write_nits=1;f.nits[0]=NAN;CHECK(read_hdr_capabilities(&source,44,&hdr)==6);
 printf("COMPOSER_COLOR_POLICY_UNIT_OK cases=%u explicit_software_native_passthrough_for_negative_attribute6=yes driver_hardware_color_capability_claim=no original_error_propagation=yes owned_C_API_slot_restored=yes repeated_install_restore=yes bounded_color_and_HDR_queries=yes invalid_errno_not_an_enum=yes setter_preflight_no_mutation=yes unsupported_tone_map_intents_rejected=yes explicit_HAL_response_fixture=yes hardware_capability_proof=separate_original_HAL_integration desktop_verified=no\n",cases);return 0;
}
