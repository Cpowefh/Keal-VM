/* Bounded partial DisplayCommand parser; original generated writer defines
 * order/nullable/sized encoding. One physical display with bounded layer metadata.
 * Fully validate all syntax BEFORE touching HWC. Unknown fields/ops fail.
 * This is not a generic/upstream compatible command engine or ready service. */
struct pending_target {int present,new_handle;int32_t slot,dataspace;int fd,fence;struct native_handle_wire wire;};
static int remaining(const AParcel *in,int32_t end,size_t bytes){int32_t pos=AParcel_getDataPosition(in);return pos>=0&&pos<=end&&bytes<=(size_t)(end-pos);}
static int read_i32(const AParcel *in,int32_t end,int32_t *value){return remaining(in,end,4)?AParcel_readInt32(in,value):STATUS_BAD_VALUE;}
static int read_i64(const AParcel *in,int32_t end,int64_t *value){return remaining(in,end,8)?AParcel_readInt64(in,value):STATUS_BAD_VALUE;}
static int read_optional(const AParcel *in,int32_t end,int32_t *value){if(read_i32(in,end,value)||(*value!=0&&*value!=1))return STATUS_BAD_VALUE;return 0;}
static int read_sized(const AParcel *in,int32_t parent,int32_t *end){int32_t start=AParcel_getDataPosition(in),size;if(read_i32(in,parent,&size)||size<4||start<0||start>parent||size>parent-start)return STATUS_BAD_VALUE;*end=start+size;return 0;}
static int exact_end(const AParcel *in,int32_t end){return AParcel_getDataPosition(in)==end?0:STATUS_BAD_VALUE;}
static void free_pending(struct pending_target *target){if(target->fd>=0)close(target->fd);if(target->fence>=0)close(target->fence);target->fd=target->fence=-1;}
#include "guest_composer_fences.inc"
/* Return transport BAD_VALUE for malformed data, positive HWC UNSUPPORTED
 * for a well-formed but deliberately unsupported schema/feature. */
static int parse_buffer(const AParcel *in,int32_t parent,struct pending_target *target,unsigned max_slots){
 int32_t buffer_end,native_end,present,count;
 if(read_sized(in,parent,&buffer_end)||read_i32(in,buffer_end,&target->slot)||read_optional(in,buffer_end,&present))return STATUS_BAD_VALUE;
 if(target->slot<0||(unsigned)target->slot>=max_slots)return 4;target->present=1;target->new_handle=present;
 if(present){
  if(read_sized(in,buffer_end,&native_end)||read_i32(in,native_end,&count))return STATUS_BAD_VALUE;if(count!=1)return count<0?STATUS_BAD_VALUE:8;
  if(AParcel_readParcelFileDescriptor(in,&target->fd)||target->fd<0||AParcel_getDataPosition(in)>native_end)return STATUS_BAD_VALUE;
  if(read_i32(in,native_end,&count))return STATUS_BAD_VALUE;if(count!=8)return count<0?STATUS_BAD_VALUE:8;
  target->wire=(struct native_handle_wire){.version=12,.fds=1,.ints=8};target->wire.data[0]=target->fd;
  for(unsigned i=0;i<8;i++)if(read_i32(in,native_end,&target->wire.data[i+1]))return STATUS_BAD_VALUE;
  if(exact_end(in,native_end))return STATUS_BAD_VALUE;
  if((uint32_t)target->wire.data[1]!=0x03141592u)return 4;
  /* This fixed gralloc encodes signed mmap size/offset in these exact words.
   * Never forward arbitrary socket/device FDs or out-of-backing byte ranges.
   * Geometry/format and general mapper validation are still out of scope. */
  struct stat backing;int32_t size=target->wire.data[3],offset=target->wire.data[4];
  if(fstat(target->fd,&backing)||!S_ISREG(backing.st_mode)||size<=0||size>256*1024*1024||offset<0||offset>=size||backing.st_size<size)return 4;
 }
 if(AParcel_readParcelFileDescriptor(in,&target->fence)||AParcel_getDataPosition(in)>buffer_end||exact_end(in,buffer_end))return STATUS_BAD_VALUE;
 return 0;
}
static int parse_target(const AParcel *in,int32_t parent,struct pending_target *target){
 int32_t end,present,count;if(read_sized(in,parent,&end)||read_optional(in,end,&present)||present!=1)return STATUS_BAD_VALUE;
 int result=parse_buffer(in,end,target,COMPOSER_MAX_TARGET_SLOTS);if(result)return result;
 if(read_i32(in,end,&target->dataspace)||read_i32(in,end,&count))return STATUS_BAD_VALUE;
 if(count!=0)return count<0?STATUS_BAD_VALUE:8; /* damage rectangles not ignored */
 if(remaining(in,end,4)){float brightness;if(AParcel_readFloat(in,&brightness))return STATUS_BAD_VALUE;if(brightness!=1.0f)return 8;}
 return exact_end(in,end);
}
#include "guest_composer_layers.inc"
#include "guest_composer_present.inc"
static int output_layer_exists(void *context,uint64_t id){return find_layer(context,id)!=NULL;}
struct display_command {uint64_t display;struct pending_target target;uint32_t layer_count;struct layer_command layers[MAX_LAYERS];int validate,accept,present,present_or_validate,has_expected_present;int64_t expected_present_ns;int32_t frame_interval_ns;};
static int parse_command(const AParcel *in,struct display_command *command){
 int32_t parent=AParcel_getDataSize(in),count,present,end;int64_t display;
 if(read_i32(in,parent,&count))return STATUS_BAD_VALUE;if(count!=1)return count<0?STATUS_BAD_VALUE:8;
 if(read_optional(in,parent,&present)||present!=1||read_sized(in,parent,&end)||read_i64(in,end,&display))return STATUS_BAD_VALUE;command->display=(uint64_t)display;
 if(read_i32(in,end,&count))return STATUS_BAD_VALUE;if(count<0)return STATUS_BAD_VALUE;if(count>MAX_LAYERS)return 8;
 command->layer_count=(uint32_t)count;for(int32_t i=0;i<count;i++){int result=parse_layer(in,end,&command->layers[i]);if(result)return result;}
 if(read_i32(in,end,&count))return STATUS_BAD_VALUE;if(count!=-1)return count< -1?STATUS_BAD_VALUE:8; /* optional matrix */
 if(read_optional(in,end,&present))return STATUS_BAD_VALUE;if(present)return 8; /* brightness */
 if(read_optional(in,end,&present))return STATUS_BAD_VALUE;if(present){int result=parse_target(in,end,&command->target);if(result)return result;}
 if(read_optional(in,end,&present))return STATUS_BAD_VALUE;if(present)return 8; /* virtual output buffer */
 if(read_optional(in,end,&present))return STATUS_BAD_VALUE;
 if(present){
  int32_t timestamp_end; /* Original ClockMonotonicTimestamp: sized int64. */
  if(read_sized(in,end,&timestamp_end)||read_i64(in,timestamp_end,&command->expected_present_ns)||exact_end(in,timestamp_end))return STATUS_BAD_VALUE;
  if(command->expected_present_ns<0)return 4;
  command->has_expected_present=1;
 }
 if(read_optional(in,end,&present))return STATUS_BAD_VALUE;command->validate=present;
 if(read_optional(in,end,&present))return STATUS_BAD_VALUE;command->accept=present;
 if(read_optional(in,end,&present))return STATUS_BAD_VALUE;command->present=present;
 if(read_optional(in,end,&present))return STATUS_BAD_VALUE;
 command->present_or_validate=present;
 if(present){
  /* No skip-validate fast path on HWC2-on-1. Run the real validate and
   * return its stage plus all changes. Only a later present can post. */
  if(command->validate||command->accept||command->present)return 4;
  command->validate=1;
 }
 if(remaining(in,end,4)&&read_i32(in,end,&command->frame_interval_ns))return STATUS_BAD_VALUE;
 if(command->frame_interval_ns<0)return 4;
 if(exact_end(in,end)||!end_input(in))return STATUS_BAD_VALUE;
 return 0;
}
/* Pinned V4 CommandResultPayload::presentOrValidate (tag 5): a sized
 * PresentOrValidate { int64 display; byte result; }. VALIDATED is 0.
 * Only sent after validateDisplay and both result queries have succeeded. */
static binder_status_t write_validated_stage(AParcel *out,uint64_t display){
 int32_t start=0;
 binder_status_t status=AParcel_writeInt32(out,1);
 if(!status)status=AParcel_writeInt32(out,5);
 if(!status)status=AParcel_writeInt32(out,1);
 if(!status)status=write_sized_begin(out,&start);
 if(!status)status=AParcel_writeInt64(out,(int64_t)display);
 if(!status)status=AParcel_writeByte(out,0);
 if(!status)status=write_sized_end(out,start);
 return status;
}
static binder_status_t execute_commands_inner(struct backend *b,const AParcel *in,AParcel *out,struct display_command *command_ptr){
 #define command (*command_ptr)
 int error=parse_command(in,&command);
 if(error){if(guest_boot_environment("KEAL_VM_COMPOSER_SERVICE_EXPERIMENT"))fprintf(stderr,"GUEST_COMPOSER_COMMAND_PARSE_FAILED error=%d position=%d bytes=%d\n",error,AParcel_getDataPosition(in),AParcel_getDataSize(in));free_pending(&command.target);return error<0?error:status_reply(out,error);}
 if(command.display!=b->display||!b->connected){free_pending(&command.target);return command_error_reply(out,2);}
 /* All syntax/layer IDs/functions preflight BEFORE the first mutation. An
  * actual HAL method failure later can leave earlier legitimate state changes,
  * as with HWC command engines generally; this is not a rollback transaction. */
 for(unsigned i=0;i<command.layer_count;i++){
  const struct layer_command *l=&command.layers[i];struct layer *allocated=find_layer(b,l->id);if(!allocated){free_pending(&command.target);return command_error_reply(out,3);}
  for(unsigned j=0;j<i;j++)if(command.layers[j].id==l->id){free_pending(&command.target);return command_error_reply(out,4);}
  error=preflight_layer_buffer(allocated,l);if(error){free_pending(&command.target);return command_error_reply(out,error);}
  error=layer_functions_available(b,l);if(error){free_pending(&command.target);return command_error_reply(out,error);}
 }
 struct target_slot *slot=command.target.present?&b->targets[command.target.slot]:NULL;
 if(command.target.present&&(unsigned)command.target.slot>=b->slot_count){free_pending(&command.target);return command_error_reply(out,4);}
 if(command.target.present&&!command.target.new_handle&&!slot->used){free_pending(&command.target);return command_error_reply(out,4);}
 error=preflight_acquire_fence(command.target.fence);if(error)return command_error_reply(out,error);

 /* Required dispatch availability is also checked before mutating metadata. */
 int required[]={command.target.present?23:0,command.validate?43:0,command.validate?8:0,command.validate?14:0,command.accept?1:0,command.present?20:0,command.present?19:0};
 for(unsigned i=0;i<sizeof(required)/sizeof(required[0]);i++)if(required[i]&&!b->hwc->function(b->hwc,required[i])){free_pending(&command.target);return command_error_reply(out,8);}
 /* All syntax/IDs/dispatch/fence types were validated without mutation. Wait
  * on the producer's REAL sync_files before setting any metadata or handles.
  * The unchanged HAL therefore receives -1 only after observed completion. */
 int64_t acquire_start=acquire_monotonic_ns();if(acquire_start<0)return command_error_reply(out,6);
 int64_t acquire_deadline=acquire_start+(int64_t)COMPOSER_ACQUIRE_BUDGET_MS*1000000LL;
 for(unsigned i=0;i<command.layer_count;i++){error=await_acquire_fence(command.layers[i].buffer.fence,acquire_deadline);if(error)return command_error_reply(out,error);}
 error=await_acquire_fence(command.target.fence,acquire_deadline);if(error)return command_error_reply(out,error);
 for(unsigned i=0;i<command.layer_count;i++){error=apply_layer(b,command.display,&command.layers[i]);if(!error)error=apply_layer_buffer(b,command.display,&command.layers[i]);if(error){free_pending(&command.target);return command_error_reply(out,error);}}
 struct validate_results validation={0};
 if(command.target.present){
  /* Keep the address stable for original adapter retention, but restore both
   * bytes and FD ownership if the real target call refuses the new handle. */
  struct native_handle_wire previous=slot->wire;int was_used=slot->used;
  if(command.target.new_handle){
   struct native_handle_wire next;error=guest_redroid_stream_copy_handle(&command.target.wire,&next,sizeof(next));
   if(error){free_pending(&command.target);return command_error_reply(out,4);}slot->wire=next;
  }
  struct hwc_region region={0};int (*target)(void*,uint64_t,const void*,int,int32_t,struct hwc_region)=(void*)b->hwc->function(b->hwc,23);
  error=target(b->hwc,command.display,&slot->wire,-1,command.target.dataspace,region);
  if(error){slot->wire=previous;slot->used=was_used;free_pending(&command.target);return command_error_reply(out,error);}
  if(command.target.new_handle){slot->used=1;command.target.fd=-1;if(was_used)close(previous.data[0]);}
  b->target_bound=1;b->display_target_live=1;b->display_target_slot=(unsigned)command.target.slot;

 }
 if(command.validate){
  int (*validate)(void*,uint64_t,uint32_t*,uint32_t*)=(void*)b->hwc->function(b->hwc,43);uint32_t changed=0,requests=0;
  if(!validate){free_pending(&command.target);return command_error_reply(out,8);}error=validate(b->hwc,command.display,&changed,&requests);
  if(error&&error!=5){free_pending(&command.target);return command_error_reply(out,error);}
  error=get_validate_results(b,command.display,&validation);if(error){free_pending(&command.target);return command_error_reply(out,error);}
  /* The CPU HWC1 adapter has no timed presentation or adaptive refresh.
   * Accept valid advisory metadata without promising its requested cadence. */
  if(!b->timing_hint_logged&&(command.has_expected_present||command.frame_interval_ns)){
   b->timing_hint_logged=1;
   fprintf(stderr,"GUEST_COMPOSER_VALIDATE_TIMING_HINT expected_ns=%lld frame_interval_ns=%d original_HWC_validate=yes timed_present=no adaptive_refresh=no present_or_validate=%d changed=%u requests=%u\n",(long long)command.expected_present_ns,command.frame_interval_ns,command.present_or_validate,validation.changed,validation.requested);
  }
 }
 if(command.accept){int (*accept)(void*,uint64_t)=(void*)b->hwc->function(b->hwc,1);if(!accept){free_pending(&command.target);return command_error_reply(out,8);}error=accept(b->hwc,command.display);if(error){free_pending(&command.target);return command_error_reply(out,error);}}
 struct present_output output;init_present_output(&output);
 if(command.present){
  if(!b->target_bound||!b->display_target_live||b->display_target_slot>=b->slot_count||
     !b->targets[b->display_target_slot].used)return command_error_reply(out,7);
  int (*present)(void*,uint64_t,int*)=(void*)b->hwc->function(b->hwc,20);if(!present){free_pending(&command.target);return command_error_reply(out,8);}b->actual_present_calls++;error=present(b->hwc,command.display,&output.present_fd);
  if(error){
   /* Also retire any synchronous stream handoff on a late HAL failure. */
   if(b->stream.fd>=0)(void)cpu_stream_take(&b->stream,NULL);
   free_present_output(&output);return command_error_reply(out,error);
  }
  int frame_fd=-1;
  if(b->stream.fd>=0){
   frame_fd=cpu_stream_take(&b->stream,&b->targets[b->display_target_slot].wire);
   if(frame_fd<0){fprintf(stderr,"GUEST_COMPOSER_STREAM_FRAME_MISMATCH\n");free_present_output(&output);return command_error_reply(out,6);}
  }
  int (*get_release)(void*,uint64_t,uint32_t*,uint64_t*,int*)=(void*)b->hwc->function(b->hwc,19);
  error=collect_release_output(b->hwc,command.display,get_release,output_layer_exists,b,&output);
  b->actual_release_query_calls+=output.query_calls;
  if(error){if(frame_fd>=0)close(frame_fd);free_present_output(&output);free_pending(&command.target);return command_error_reply(out,error);}
  b->observed_release_entries+=output.count;
  for(unsigned i=0;i<output.count;i++)if(output.fds[i]>=0)b->observed_release_fds++;
  if(output.present_fd>=0)b->observed_present_fds++;
  if(b->stream.fd>=0||guest_boot_environment("KEAL_VM_DISPLAY_SOCKET")){
   int64_t deadline=acquire_monotonic_ns();error=deadline<0?6:await_acquire_fence(output.present_fd,deadline+(int64_t)COMPOSER_ACQUIRE_BUDGET_MS*1000000LL);
   if(!error)error=composer_display_send(b,frame_fd>=0?frame_fd:b->targets[b->display_target_slot].wire.data[0]);
  }
  if(frame_fd>=0)close(frame_fd);
  if(error){free_present_output(&output);return command_error_reply(out,error);}
 }
 if(command.target.present)b->target_bound=1;
 free_pending(&command.target);binder_status_t result=status_reply(out,0);
 /* Original CPU HWC may legitimately return -1 for synchronous completion.
  * Do NOT synthesize a fence. Only real returned fence FDs get a payload. */
 if(!result)result=AParcel_writeInt32(out,command.present_or_validate+(command.present?(int32_t)present_result_count(&output):0)+(validation.changed?1:0)+((validation.display_requests||validation.requested)?1:0));
 if(!result&&validation.changed)result=write_validate_result(out,command.display,1,0,validation.changed,validation.layer_ids,validation.types);
 if(!result&&(validation.display_requests||validation.requested))result=write_validate_result(out,command.display,2,validation.display_requests,validation.requested,validation.request_ids,validation.requests);
 if(!result&&command.present_or_validate)result=write_validated_stage(out,command.display);
 if(!result&&command.present)result=write_present_outputs(out,command.display,&output);
 free_present_output(&output);return result;
}
 #undef command
static binder_status_t execute_commands(struct backend *b,const AParcel *in,AParcel *out){
 /* Keep bounded 128-layer parsing storage off the Binder worker stack. */
 struct display_command *command=calloc(1,sizeof(*command));if(!command)return STATUS_NO_MEMORY;command->target.fd=command->target.fence=-1;
 for(unsigned i=0;i<MAX_LAYERS;i++)command->layers[i].buffer.fd=command->layers[i].buffer.fence=-1;
 binder_status_t status=execute_commands_inner(b,in,out,command);free_pending(&command->target);for(unsigned i=0;i<MAX_LAYERS;i++)free_pending(&command->layers[i].buffer);free(command);return status;
}
