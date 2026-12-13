/* Production-only Binder codec for bounded color/HDR operations. */
static binder_status_t color_dispatch(struct backend *b,transaction_code_t code,const AParcel *in,AParcel *out){
 int64_t display;int32_t mode,intent;int error;
 if(AParcel_readInt64(in,&display))return STATUS_BAD_VALUE;
 if(code==7){
  if(!end_input(in))return STATUS_BAD_VALUE;struct composer_color_list list;error=read_color_modes(&b->colors,(uint64_t)display,&list);
  binder_status_t result=status_reply(out,error);return result||error?result:AParcel_writeInt32Array(out,list.values,(int32_t)list.count);
 }
 if(code==24||code==35){
  if(AParcel_readInt32(in,&mode))return STATUS_BAD_VALUE;if(code==35&&AParcel_readInt32(in,&intent))return STATUS_BAD_VALUE;if(!end_input(in))return STATUS_BAD_VALUE;
  error=code==24?legacy_render_intent(&b->colors,(uint64_t)display,mode):apply_legacy_color_mode(&b->colors,(uint64_t)display,mode,intent);
  binder_status_t result=status_reply(out,error);if(result||error||code==35)return result;int32_t colorimetric=0;return AParcel_writeInt32Array(out,&colorimetric,1);
 }
 if(code==19){
  if(!end_input(in))return STATUS_BAD_VALUE;struct composer_hdr_result hdr;error=read_hdr_capabilities(&b->colors,(uint64_t)display,&hdr);binder_status_t result=status_reply(out,error);if(result||error)return result;
  result=AParcel_writeInt32(out,1);int32_t start=0;if(!result)result=write_sized_begin(out,&start);
  if(!result)result=AParcel_writeInt32Array(out,hdr.types.values,(int32_t)hdr.types.count);
  if(!result)result=AParcel_writeFloat(out,hdr.max_luminance);if(!result)result=AParcel_writeFloat(out,hdr.max_average_luminance);if(!result)result=AParcel_writeFloat(out,hdr.min_luminance);
  if(!result)result=write_sized_end(out,start);return result;
 }
 return STATUS_UNKNOWN_TRANSACTION;
}
