/* Fixed original LayerCommand parcel schema -> ORIGINAL HWC2 layer methods.
 * No C++ object/vtable creation, no forced client type, no fabricated requests.
 * Pinned Redroid layer buffers with bounded real acquire wait; sideband/HDR/matrix/
 * non-unit brightness/newer commands remain explicit UNSUPPORTED.
 * Bounded metadata-only path supports actual HWC-requested client composition.
 */
#define MAX_COMMAND_RECTS 16
struct composer_rect {int32_t left,top,right,bottom;};
struct composer_frect {float left,top,right,bottom;};
struct composer_color {uint8_t r,g,b,a;};
struct layer_command {
 struct pending_target buffer;
 uint64_t id;uint32_t fields;int32_t cursor_x,cursor_y,blend,composition,dataspace,transform,z;
 struct composer_rect frame;struct composer_frect crop;float alpha,color[4];
 int damage_present,visible_present;uint32_t damage_count,visible_count;
 struct composer_rect damage[MAX_COMMAND_RECTS],visible[MAX_COMMAND_RECTS];
};
enum {L_CURSOR=1u,L_BLEND=2u,L_COLOR=4u,L_COMPOSITION=8u,L_DATASPACE=16u,L_FRAME=32u,L_ALPHA=64u,L_CROP=128u,L_TRANSFORM=256u,L_Z=512u};
static int read_finite(const AParcel *in,int32_t end,float *out){if(!remaining(in,end,4)||AParcel_readFloat(in,out)||!isfinite(*out))return STATUS_BAD_VALUE;return 0;}
static int read_rect(const AParcel *in,int32_t parent,struct composer_rect *rect){int32_t end;if(read_sized(in,parent,&end)||read_i32(in,end,&rect->left)||read_i32(in,end,&rect->top)||read_i32(in,end,&rect->right)||read_i32(in,end,&rect->bottom)||exact_end(in,end))return STATUS_BAD_VALUE;if(rect->left>rect->right||rect->top>rect->bottom)return 4;return 0;}
static int read_regions(const AParcel *in,int32_t end,int *present,uint32_t *count,struct composer_rect *rects){
 int32_t n;if(read_i32(in,end,&n))return STATUS_BAD_VALUE;if(n==-1){*present=0;return 0;}if(n<0)return STATUS_BAD_VALUE;if(n>MAX_COMMAND_RECTS)return 8;*present=1;*count=(uint32_t)n;
 for(int32_t i=0;i<n;i++){int32_t element;if(read_optional(in,end,&element)||element!=1)return STATUS_BAD_VALUE;int result=read_rect(in,end,&rects[i]);if(result)return result;}return 0;
}
static int read_wrapped_i32(const AParcel *in,int32_t end,uint32_t bit,uint32_t *fields,int32_t *out){int32_t present,nested;if(read_optional(in,end,&present))return STATUS_BAD_VALUE;if(!present)return 0;if(read_sized(in,end,&nested)||read_i32(in,nested,out)||exact_end(in,nested))return STATUS_BAD_VALUE;*fields|=bit;return 0;}
static int parse_layer(const AParcel *in,int32_t parent,struct layer_command *layer){
 int32_t end,present,nested;int64_t id;int result;
 if(read_optional(in,parent,&present)||present!=1||read_sized(in,parent,&end)||read_i64(in,end,&id))return STATUS_BAD_VALUE;layer->id=(uint64_t)id;
 if(read_optional(in,end,&present))return STATUS_BAD_VALUE;
 if(present){if(read_sized(in,end,&nested)||read_i32(in,nested,&layer->cursor_x)||read_i32(in,nested,&layer->cursor_y)||exact_end(in,nested))return STATUS_BAD_VALUE;layer->fields|=L_CURSOR;}
 if(read_optional(in,end,&present))return STATUS_BAD_VALUE;if(present){result=parse_buffer(in,end,&layer->buffer,COMPOSER_MAX_LAYER_BUFFER_SLOTS);if(result)return result;} /* real original setLayerBuffer */
 result=read_regions(in,end,&layer->damage_present,&layer->damage_count,layer->damage);if(result)return result;
 result=read_wrapped_i32(in,end,L_BLEND,&layer->fields,&layer->blend);if(result)return result;if((layer->fields&L_BLEND)&&(layer->blend<0||layer->blend>3))return 4;
 if(read_optional(in,end,&present))return STATUS_BAD_VALUE;
 if(present){if(read_sized(in,end,&nested))return STATUS_BAD_VALUE;for(unsigned i=0;i<4;i++){if(read_finite(in,nested,&layer->color[i]))return STATUS_BAD_VALUE;if(layer->color[i]<0||layer->color[i]>1)return 4;}if(exact_end(in,nested))return STATUS_BAD_VALUE;layer->fields|=L_COLOR;}
 result=read_wrapped_i32(in,end,L_COMPOSITION,&layer->fields,&layer->composition);if(result)return result;if((layer->fields&L_COMPOSITION)&&(layer->composition<1||layer->composition>5))return 4;
 result=read_wrapped_i32(in,end,L_DATASPACE,&layer->fields,&layer->dataspace);if(result)return result;
 if(read_optional(in,end,&present))return STATUS_BAD_VALUE;if(present){result=read_rect(in,end,&layer->frame);if(result)return result;layer->fields|=L_FRAME;}
 if(read_optional(in,end,&present))return STATUS_BAD_VALUE;if(present){if(read_sized(in,end,&nested)||read_finite(in,nested,&layer->alpha)||exact_end(in,nested))return STATUS_BAD_VALUE;if(layer->alpha<0||layer->alpha>1)return 4;layer->fields|=L_ALPHA;}
 if(read_optional(in,end,&present))return STATUS_BAD_VALUE;if(present)return 8; /* sideband */
 if(read_optional(in,end,&present))return STATUS_BAD_VALUE;
 if(present){if(read_sized(in,end,&nested)||read_finite(in,nested,&layer->crop.left)||read_finite(in,nested,&layer->crop.top)||read_finite(in,nested,&layer->crop.right)||read_finite(in,nested,&layer->crop.bottom)||exact_end(in,nested))return STATUS_BAD_VALUE;if(layer->crop.left>layer->crop.right||layer->crop.top>layer->crop.bottom)return 4;layer->fields|=L_CROP;}
 result=read_wrapped_i32(in,end,L_TRANSFORM,&layer->fields,&layer->transform);if(result)return result;if((layer->fields&L_TRANSFORM)&&(layer->transform<0||layer->transform>7))return 4;
 result=read_regions(in,end,&layer->visible_present,&layer->visible_count,layer->visible);if(result)return result;
 result=read_wrapped_i32(in,end,L_Z,&layer->fields,&layer->z);if(result)return result;
 int32_t count;if(read_i32(in,end,&count))return STATUS_BAD_VALUE;if(count!=-1)return count< -1?STATUS_BAD_VALUE:8; /* color matrix */
 /* Pinned SF sends LayerBrightness(1.0) even for an SDR CPU layer.
  * Identity is lossless; this adapter cannot dim or apply an HDR curve. */
 if(read_optional(in,end,&present))return STATUS_BAD_VALUE;
 if(present){
  float value;
  if(read_sized(in,end,&nested)||read_finite(in,nested,&value)||exact_end(in,nested))return STATUS_BAD_VALUE;
  if(value<0.0f||value>1.0f)return 4;
  if(value!=1.0f)return 8;
 }
 /* Per-frame metadata and HDR blobs: absent only. */
 for(unsigned i=0;i<2;i++){if(read_i32(in,end,&count))return STATUS_BAD_VALUE;if(count!=-1)return count< -1?STATUS_BAD_VALUE:8;}
 /* The original first LayerCommand encodes no blocking area as [0,0,0,0].
  * Reject any nonempty region rather than pretending to support occlusion. */
 if(read_i32(in,end,&count)||count< -1)return STATUS_BAD_VALUE;
 if(count>MAX_COMMAND_RECTS)return 8;
 for(int i=0;i<count;i++){
  struct composer_rect block;
  if(read_optional(in,end,&present)||!present)return STATUS_BAD_VALUE;
  result=read_rect(in,end,&block);if(result)return result;
  if(block.left!=block.right&&block.top!=block.bottom)return 8;
 }
 if(remaining(in,end,4)){if(read_i32(in,end,&count))return STATUS_BAD_VALUE;if(count!=-1)return count< -1?STATUS_BAD_VALUE:8;} /* buffer slots to clear */
 if(remaining(in,end,4)){if(read_i32(in,end,&count))return STATUS_BAD_VALUE;if(count!=0)return 8;} /* lifecycle command */
 if(remaining(in,end,4)){if(read_i32(in,end,&count))return STATUS_BAD_VALUE;if(count!=0)return 8;} /* new buffer slot count */
 return exact_end(in,end);
}
static struct layer *find_layer(struct backend *b,uint64_t id){for(unsigned i=0;i<MAX_LAYERS;i++)if(b->layers[i].used&&b->layers[i].id==id)return &b->layers[i];return NULL;}
static int layer_functions_available(struct backend *b,const struct layer_command *l){
 static const struct {uint32_t bit;int32_t function;} map[]={{L_CURSOR,26},{L_BLEND,27},{L_COLOR,29},{L_COMPOSITION,30},{L_DATASPACE,31},{L_FRAME,32},{L_ALPHA,33},{L_CROP,35},{L_TRANSFORM,37},{L_Z,39}};
 for(unsigned i=0;i<sizeof(map)/sizeof(map[0]);i++)if((l->fields&map[i].bit)&&!b->hwc->function(b->hwc,map[i].function))return 8;
 if(l->buffer.present&&!b->hwc->function(b->hwc,28))return 8;
 if(l->damage_present&&!b->hwc->function(b->hwc,36))return 8;if(l->visible_present&&!b->hwc->function(b->hwc,38))return 8;return 0;
}
static int preflight_layer_buffer(const struct layer *allocated,const struct layer_command *command){
 const struct pending_target *p=&command->buffer;if(!p->present)return 0;
 if(!allocated->buffers||p->slot<0||(unsigned)p->slot>=allocated->slot_count)return 4;
 if(!p->new_handle&&!allocated->buffers[p->slot].used)return 4;
 /* File identity/status comes from the actual kernel sync_file ioctl. */
 return preflight_acquire_fence(p->fence);
}
static int apply_layer_buffer(struct backend *b,uint64_t display,struct layer_command *command){
 struct pending_target *p=&command->buffer;if(!p->present)return 0;struct layer *allocated=find_layer(b,command->id);if(!allocated)return 3;
 struct target_slot *slot=&allocated->buffers[p->slot];struct native_handle_wire previous=slot->wire;int was_used=slot->used;
 if(p->new_handle){struct native_handle_wire next;int result=guest_redroid_stream_copy_handle(&p->wire,&next,sizeof(next));if(result)return 4;slot->wire=next;}
 int (*buffer)(void*,uint64_t,uint64_t,const void*,int)=(void*)b->hwc->function(b->hwc,28);
 int result=buffer(b->hwc,display,command->id,&slot->wire,-1);
 if(result){slot->wire=previous;slot->used=was_used;return result;}
 if(p->new_handle){slot->used=1;p->fd=-1;if(was_used)close(previous.data[0]);}allocated->active_slot=p->slot;return 0;
}
static int apply_layer(struct backend *b,uint64_t display,const struct layer_command *l){
 int error=0;
 #define CALL_LAYER(bit,desc,type,args) do{if(l->fields&(bit)){type fn=(void*)b->hwc->function(b->hwc,(desc));error=fn args;if(error)return error;}}while(0)
 /* C function typedefs preserve actual AArch64 aggregate/HFA parameter ABI. */
 typedef int (*two_int)(void*,uint64_t,uint64_t,int32_t,int32_t);
 typedef int (*one_int)(void*,uint64_t,uint64_t,int32_t);
 typedef int (*one_rect)(void*,uint64_t,uint64_t,struct composer_rect);
 typedef int (*one_frect)(void*,uint64_t,uint64_t,struct composer_frect);
 typedef int (*one_float)(void*,uint64_t,uint64_t,float);
 typedef int (*one_color)(void*,uint64_t,uint64_t,struct composer_color);
 CALL_LAYER(L_CURSOR,26,two_int,(b->hwc,display,l->id,l->cursor_x,l->cursor_y));
 CALL_LAYER(L_BLEND,27,one_int,(b->hwc,display,l->id,l->blend));
 struct composer_color color={(uint8_t)(l->color[0]*255),(uint8_t)(l->color[1]*255),(uint8_t)(l->color[2]*255),(uint8_t)(l->color[3]*255)};
 CALL_LAYER(L_COLOR,29,one_color,(b->hwc,display,l->id,color));
 CALL_LAYER(L_COMPOSITION,30,one_int,(b->hwc,display,l->id,l->composition));
 CALL_LAYER(L_DATASPACE,31,one_int,(b->hwc,display,l->id,l->dataspace));
 CALL_LAYER(L_FRAME,32,one_rect,(b->hwc,display,l->id,l->frame));
 CALL_LAYER(L_ALPHA,33,one_float,(b->hwc,display,l->id,l->alpha));
 CALL_LAYER(L_CROP,35,one_frect,(b->hwc,display,l->id,l->crop));
 CALL_LAYER(L_TRANSFORM,37,one_int,(b->hwc,display,l->id,l->transform));
 CALL_LAYER(L_Z,39,one_int,(b->hwc,display,l->id,l->z));
 #undef CALL_LAYER
 if(l->damage_present){int (*fn)(void*,uint64_t,uint64_t,struct hwc_region)=(void*)b->hwc->function(b->hwc,36);struct hwc_region region={l->damage_count,l->damage};error=fn(b->hwc,display,l->id,region);if(error)return error;}
 if(l->visible_present){int (*fn)(void*,uint64_t,uint64_t,struct hwc_region)=(void*)b->hwc->function(b->hwc,38);struct hwc_region region={l->visible_count,l->visible};error=fn(b->hwc,display,l->id,region);if(error)return error;}
 return 0;
}
struct validate_results {uint32_t changed,requested;int32_t display_requests;uint64_t layer_ids[MAX_LAYERS],request_ids[MAX_LAYERS];int32_t types[MAX_LAYERS],requests[MAX_LAYERS];};
static int get_validate_results(struct backend *b,uint64_t display,struct validate_results *r){
 int (*changed)(void*,uint64_t,uint32_t*,uint64_t*,int32_t*)=(void*)b->hwc->function(b->hwc,8);
 int (*requests)(void*,uint64_t,int32_t*,uint32_t*,uint64_t*,int32_t*)=(void*)b->hwc->function(b->hwc,14);
 if(!changed||!requests)return 8;
 uint32_t count=0;int error=changed(b->hwc,display,&count,NULL,NULL);if(error)return error;if(count>MAX_LAYERS)return 6;
 r->changed=count;error=changed(b->hwc,display,&r->changed,r->layer_ids,r->types);if(error)return error;if(r->changed>count)return 6;
 for(unsigned i=0;i<r->changed;i++)if(!find_layer(b,r->layer_ids[i])||r->types[i]<1||r->types[i]>5)return 6;
 count=0;error=requests(b->hwc,display,&r->display_requests,&count,NULL,NULL);if(error)return error;if(count>MAX_LAYERS)return 6;
 r->requested=count;error=requests(b->hwc,display,&r->display_requests,&r->requested,r->request_ids,r->requests);if(error)return error;if(r->requested>count)return 6;
 for(unsigned i=0;i<r->requested;i++)if(!find_layer(b,r->request_ids[i]))return 6;
 return 0;
}
#include "guest_composer_parcel.inc"
static binder_status_t write_validate_result(AParcel *out,uint64_t display,int tag,int32_t display_requests,uint32_t count,const uint64_t *ids,const int32_t *values){
 binder_status_t s=AParcel_writeInt32(out,1); /* array element presence */
 if(!s)s=AParcel_writeInt32(out,tag);if(!s)s=AParcel_writeInt32(out,1);int32_t start=0;if(!s)s=write_sized_begin(out,&start);
 if(!s)s=AParcel_writeInt64(out,(int64_t)display);if(!s&&tag==2)s=AParcel_writeInt32(out,display_requests);if(!s)s=AParcel_writeInt32(out,(int32_t)count);
 for(uint32_t i=0;i<count&&!s;i++){s=AParcel_writeInt32(out,1);int32_t element=0;if(!s)s=write_sized_begin(out,&element);if(!s)s=AParcel_writeInt64(out,(int64_t)ids[i]);if(!s)s=AParcel_writeInt32(out,values[i]);if(!s)s=write_sized_end(out,element);}
 if(!s)s=write_sized_end(out,start);return s;
}

/* A syntactically decoded command may fail at the real HWC. AIDL executeCommands
 * reports that as a CommandError union, distinct from malformed Parcel transport
 * errors or unsupported schema. This bounded engine has one display command,
 * therefore commandIndex is genuinely 0, not an invented success/status. */
static binder_status_t command_error_reply(AParcel *out,int32_t error){
 binder_status_t s=status_reply(out,0);if(!s)s=AParcel_writeInt32(out,1);if(!s)s=AParcel_writeInt32(out,1);if(!s)s=AParcel_writeInt32(out,0);if(!s)s=AParcel_writeInt32(out,1);
 int32_t start=0;if(!s)s=write_sized_begin(out,&start);if(!s)s=AParcel_writeInt32(out,0);if(!s)s=AParcel_writeInt32(out,error);if(!s)s=write_sized_end(out,start);return s;
}
