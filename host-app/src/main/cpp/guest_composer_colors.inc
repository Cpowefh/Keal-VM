/* Bounded original-HWC color/HDR queries and explicit legacy COLORIMETRIC
 * mapping. This adapter is pinned to HWC2-on-HWC1; only the unchanged original
 * setColorMode entry point accepts the shim-defined software NATIVE mode. COLORIMETRIC=0 means
 * no extra rendering intent. Other intents are UNSUPPORTED, not emulated as
 * tone-mapping/wide gamut. Do not expose driver errno values as AIDL enums. */
#define COMPOSER_COLOR_LIMIT 64u
struct composer_color_source {void *device;void *(*function)(void*,int32_t);uint64_t display;uint64_t color_query_calls,hdr_query_calls,set_color_calls;};
struct composer_color_list {uint32_t count;int32_t values[COMPOSER_COLOR_LIMIT];};
struct composer_hdr_result {struct composer_color_list types;float max_luminance,max_average_luminance,min_luminance;};
static int color_hal_error(int error){return error>=0&&error<=8?error:6;}
static int read_color_modes(struct composer_color_source *s,uint64_t display,struct composer_color_list *out){
 memset(out,0,sizeof(*out));if(display!=s->display)return 2;
 int (*get)(void*,uint64_t,uint32_t*,int32_t*)=(void*)s->function(s->device,10);if(!get)return 8;
 uint32_t count=0;s->color_query_calls++;int error=get(s->device,display,&count,NULL);if(error)return color_hal_error(error);if(count>COMPOSER_COLOR_LIMIT)return 6;
 uint32_t actual=count;s->color_query_calls++;error=get(s->device,display,&actual,out->values);if(error)return color_hal_error(error);if(actual>count)return 6;
 for(unsigned i=0;i<actual;i++){
  if(out->values[i]<0||out->values[i]>12)return 8;
  for(unsigned j=0;j<i;j++)if(out->values[i]==out->values[j])return 6;
 }
 out->count=actual;return 0;
}
static int legacy_color_mode_supported(struct composer_color_source *s,uint64_t display,int32_t mode){
 if(display!=s->display)return 2;if(mode<0||mode>12)return 4;
 struct composer_color_list list;int error=read_color_modes(s,display,&list);if(error)return error;
 for(unsigned i=0;i<list.count;i++)if(list.values[i]==mode)return 0;return 4;
}
static int legacy_render_intent(struct composer_color_source *s,uint64_t display,int32_t mode){
 int error=legacy_color_mode_supported(s,display,mode);if(error)return error;
 /* Do not advertise a compatibility operation with no real accepting setter. */
 if(!s->function(s->device,24))return 8;return 0;
}
static int apply_legacy_color_mode(struct composer_color_source *s,uint64_t display,int32_t mode,int32_t intent){
 if(display!=s->display)return 2;if(mode<0||mode>12||intent<0||intent>3)return 4;
 if(intent!=0)return 8;int error=legacy_color_mode_supported(s,display,mode);if(error)return error;
 int (*set)(void*,uint64_t,int32_t)=(void*)s->function(s->device,24);if(!set)return 8;
 s->set_color_calls++;return color_hal_error(set(s->device,display,mode));
}
static int read_hdr_capabilities(struct composer_color_source *s,uint64_t display,struct composer_hdr_result *out){
 memset(out,0,sizeof(*out));if(display!=s->display)return 2;
 int (*get)(void*,uint64_t,uint32_t*,int32_t*,float*,float*,float*)=(void*)s->function(s->device,17);if(!get)return 8;
 /* The original legacy adapter writes only count=0 when there is no HDR.
  * Zero-initialized nits are then unused wire defaults, not physical measures. */
 uint32_t count=0;s->hdr_query_calls++;int error=get(s->device,display,&count,NULL,&out->max_luminance,&out->max_average_luminance,&out->min_luminance);if(error)return color_hal_error(error);if(count>COMPOSER_COLOR_LIMIT)return 6;
 uint32_t actual=count;s->hdr_query_calls++;error=get(s->device,display,&actual,out->types.values,&out->max_luminance,&out->max_average_luminance,&out->min_luminance);if(error)return color_hal_error(error);if(actual>count)return 6;
 for(unsigned i=0;i<actual;i++){
  if(out->types.values[i]<1||out->types.values[i]>4)return 8;
  for(unsigned j=0;j<i;j++)if(out->types.values[i]==out->types.values[j])return 6;
 }
 if(!isfinite(out->max_luminance)||!isfinite(out->max_average_luminance)||!isfinite(out->min_luminance))return 6;
 out->types.count=actual;return 0;
}
