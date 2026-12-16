/* Explicit developer fixture: actual original adapter chooses CLIENT; parser
 * must return that choice, never force it or suppress non-empty validate output.
 * Kept as live layers through real shader/client-target stream presentation. */
static int64_t test_layer_ids[2];
static void layer_i32(AParcel *out,int32_t value){assert(AParcel_writeInt32(out,value)==0);}
static void layer_i64(AParcel *out,int64_t value){assert(AParcel_writeInt64(out,value)==0);}
static void layer_scalar(AParcel *out,int32_t value){layer_i32(out,1);int32_t start=begin(out);layer_i32(out,value);finish(out,start);}
static void layer_float(AParcel *out,float value){layer_i32(out,1);int32_t start=begin(out);assert(AParcel_writeFloat(out,value)==0);finish(out,start);}
static void layer_rect(AParcel *out){int32_t start=begin(out);layer_i32(out,0);layer_i32(out,0);layer_i32(out,16);layer_i32(out,16);finish(out,start);}
static void encode_layer(AParcel *out,int64_t id,int composition,int test){
 layer_i32(out,1);int32_t start=begin(out);layer_i64(out,id);
 if(test==1){int32_t end=AParcel_getDataPosition(out);assert(AParcel_setDataPosition(out,start)==0);layer_i32(out,3);assert(AParcel_setDataPosition(out,end)==0);return;}
 layer_i32(out,0); /* cursor absent */
 layer_i32(out,test==2?1:0); /* test2 is intentionally malformed Buffer body */
 layer_i32(out,test==3?17:0); /* damage rects */
 layer_scalar(out,1); /* blend NONE */
 layer_i32(out,1);int32_t color=begin(out);assert(AParcel_writeFloat(out,1)==0&&AParcel_writeFloat(out,0)==0&&AParcel_writeFloat(out,0)==0&&AParcel_writeFloat(out,1)==0);finish(out,color);
 layer_scalar(out,composition);
 layer_scalar(out,0); /* dataspace unknown (real original call) */
 layer_i32(out,1);layer_rect(out); /* frame */
 layer_float(out,test==4?__builtin_nanf(""):1.0f);
 layer_i32(out,0); /* sideband absent */
 layer_i32(out,1);int32_t crop=begin(out);assert(AParcel_writeFloat(out,0)==0&&AParcel_writeFloat(out,0)==0&&AParcel_writeFloat(out,16)==0&&AParcel_writeFloat(out,16)==0);finish(out,crop);
 layer_scalar(out,0); /* transform none */
 layer_i32(out,1);layer_i32(out,1);layer_rect(out); /* visible region */
 layer_scalar(out,(int32_t)(id&0xffff)); /* z */
 layer_i32(out,-1); /* matrix */
 if(test==11){layer_i32(out,1);layer_i32(out,4);} /* missing float */
 else layer_float(out,test==7?0.5f:test==8?__builtin_nanf(""):test==9?1.1f:1.0f);
 layer_i32(out,-1);layer_i32(out,-1); /* optional metadata/blob */
 layer_i32(out,1);layer_i32(out,1);
 if(test==10)layer_rect(out); /* nonempty blocking area unsupported */
 else {int32_t empty=begin(out);for(unsigned i=0;i<4;i++)layer_i32(out,0);finish(out,empty);}
 layer_i32(out,-1); /* slots */
 layer_i32(out,0);layer_i32(out,0);finish(out,start);
}
static void encode_layer_display(AParcel *out,int metadata,int validate,int accept,int test){
 layer_i32(out,1);layer_i32(out,1);int32_t command=begin(out);layer_i64(out,(int64_t)aidl_display);
 layer_i32(out,metadata?2:0);
 if(metadata){encode_layer(out,test_layer_ids[0],2,test);encode_layer(out,test==5?test_layer_ids[0]+999:test==6?test_layer_ids[0]:test_layer_ids[1],2,0);}
 layer_i32(out,-1);layer_i32(out,0);layer_i32(out,0);layer_i32(out,0);layer_i32(out,0);
 int pov=metadata&&(test==0||test>=12);
 layer_i32(out,pov?test==12:validate);layer_i32(out,pov?test==13:accept);
 layer_i32(out,test==14);layer_i32(out,pov);layer_i32(out,pov?33333333:0);finish(out,command);
}
static unsigned read_validate_payload(AParcel *out,int expected_changed){
 int32_t payloads,present,tag,size,count,type;int64_t display;assert(AParcel_readInt32(out,&payloads)==0&&payloads>=0&&payloads<=3);unsigned seen=0,stage=0;
 void *lib=dlopen("android.hardware.graphics.composer3-V4-ndk.so",RTLD_NOW|RTLD_LOCAL);assert(lib);
 int (*original_scalar_read)(void*,const AParcel*)=(void*)dlsym(lib,"_ZN4aidl7android8hardware8graphics9composer323ChangedCompositionLayer14readFromParcelEPK7AParcel");assert(original_scalar_read);
 for(int i=0;i<payloads;i++){
  assert(AParcel_readInt32(out,&present)==0&&present==1&&AParcel_readInt32(out,&tag)==0&&AParcel_readInt32(out,&present)==0&&present==1);int32_t start=AParcel_getDataPosition(out);
  if(tag==5){
   int (*read_stage)(void*,const AParcel*)=(void*)dlsym(lib,"_ZN4aidl7android8hardware8graphics9composer317PresentOrValidate14readFromParcelEPK7AParcel");
   struct {int64_t display;int8_t result,pad[7];} decoded={.display=-1,.result=-1};
   assert(!stage&&read_stage&&read_stage(&decoded,out)==0&&decoded.display==(int64_t)aidl_display&&decoded.result==0);
   assert(AParcel_getDataPosition(out)==start+16);stage=1;continue;
  }
  assert(AParcel_readInt32(out,&size)==0&&size>=16&&AParcel_readInt64(out,&display)==0&&display==(int64_t)aidl_display);
  if(tag==2){assert(AParcel_readInt32(out,&type)==0);fprintf(stderr,"ORIGINAL_HWC_DISPLAY_REQUESTS mask=%d\n",type);}else assert(tag==1);
  assert(AParcel_readInt32(out,&count)==0&&count>=0&&count<=2);
  for(int j=0;j<count;j++){
   assert(AParcel_readInt32(out,&present)==0&&present==1);
   /* Original generated reader operates on this trivially copyable scalar
    * parcelable layout, not any synthetic vtable/shared_ptr/interface. */
   struct {int64_t id;int32_t value,pad;} scalar={0};assert(original_scalar_read(&scalar,out)==0);
   if(tag==1){assert(scalar.value==1);unsigned index=scalar.id==test_layer_ids[0]?0:scalar.id==test_layer_ids[1]?1:99;assert(index<2&&!(seen&(1u<<index)));seen|=1u<<index;}
  }
  assert(AParcel_getDataPosition(out)==start+size);
 }
 assert(stage==(unsigned)expected_changed);
 assert(AParcel_getDataPosition(out)==AParcel_getDataSize(out));if(!(expected_changed?seen==3:seen==0))fprintf(stderr,"VALIDATE_RESULT_MISMATCH expected_changed=%d observed_layer_mask=%u\n",expected_changed,seen);assert(expected_changed?seen==3:seen==0);dlclose(lib);return seen;
}
static void setup_original_client_layers(void){
 for(unsigned i=0;i<2;i++){AParcel *in=NULL;assert(AIBinder_prepareTransaction(client,&in)==0);layer_i64(in,(int64_t)aidl_display);layer_i32(in,4);AParcel *out=call(client,1,&in);assert(AParcel_readInt64(out,&test_layer_ids[i])==0);AParcel_delete(out);}
 unsigned fd_base=count_entries("/proc/self/fd");
 for(unsigned repeat=0;repeat<64;repeat++)for(int test=1;test<=14;test++){
  AParcel *in=NULL,*out=NULL;assert(AIBinder_prepareTransaction(client,&in)==0);encode_layer_display(in,1,1,0,test);binder_status_t result=AIBinder_transact(client,5,&in,&out,0);
  if(test==1||test==2||test==4||test==8||test==11){assert(result==STATUS_BAD_VALUE);}else{int expected=test==5?3:(test==6||test==9||test>=12)?4:8;assert(result==0);AStatus *status=NULL;assert(AParcel_readStatusHeader(out,&status)==0);if(test==5||test==6){assert(AStatus_isOk(status));assert_command_error(out,expected);}else assert(AStatus_getExceptionCode(status)==EX_SERVICE_SPECIFIC&&AStatus_getServiceSpecificError(status)==expected);AStatus_delete(status);}
  if(in)AParcel_delete(in);if(out)AParcel_delete(out);
 }
 assert(count_entries("/proc/self/fd")==fd_base);
 /* Original hwc_prepare at +0x5a24 chooses CLIENT only for an actually
  * accepted output peer (atomic byte +0xe4a0 via GOT+d118). No consumer means
  * a legitimate different HAL answer, not permission to fake CLIENT types.
  * After rejection tests, connect and observe that ORIGINAL flag read-only,
  * behind the shipped immutable-image gate; no stores or forced readiness. */
 start_fresh_frame_consumer();
 void *driver=dlopen("/vendor/lib64/hw/hwcomposer.redroid.so",RTLD_NOW|RTLD_LOCAL);assert(driver);void *module=dlsym(driver,"HMI");int (*validate_module)(const void*)=(void*)dlsym(RTLD_DEFAULT,"guest_redroid_stream_validate_module");assert(validate_module&&validate_module(module)==0);Dl_info original;assert(dladdr(module,&original));
 const unsigned char *connected=(const unsigned char*)original.dli_fbase+0xe4a0;unsigned accepted=0;
 for(unsigned retry=0;retry<1000;retry++){accepted=__atomic_load_n(connected,__ATOMIC_ACQUIRE);if(accepted)break;usleep(1000);}assert(accepted==1);dlclose(driver);
 printf("GUEST_COMPOSER_ORIGINAL_PEER_ACCEPTED unchanged_driver_atomic_flag=%u read_only=yes\n",accepted);
 AParcel *in=NULL;assert(AIBinder_prepareTransaction(client,&in)==0);encode_layer_display(in,1,1,0,0);AParcel *out=call(client,5,&in);assert(read_validate_payload(out,1)==3);AParcel_delete(out);
 assert(AIBinder_prepareTransaction(client,&in)==0);encode_layer_display(in,0,0,1,0);out=call(client,5,&in);assert(read_validate_payload(out,0)==0);AParcel_delete(out);
 layer_prevalidated=1;
}
static void verify_stale_layer_after_present(void){
 /* A real present has retired HWC1's cached validation. Submit an invalid
  * DEVICE update; test_surfaceflinger_timing immediately performs a fresh
  * validation and requires no new DEVICE->CLIENT changes for either layer. */
 AParcel *in=NULL,*out=NULL;
 assert(AIBinder_prepareTransaction(client,&in)==0);encode_layer_display(in,1,1,0,5);
 assert(AIBinder_transact(client,5,&in,&out,0)==0);AStatus *status=NULL;
 assert(AParcel_readStatusHeader(out,&status)==0&&AStatus_isOk(status));assert_command_error(out,3);AStatus_delete(status);AParcel_delete(out);
}
static void report_layer_checks(void){
 puts("GUEST_COMPOSER_LAYER_COMMANDS_OK original_metadata_methods=yes real_DEVICE_to_CLIENT_changes=2 original_generated_scalar_result_reader=yes CommandError_original_reader=yes actual_accept=yes malformed_or_rejected=896 identity_brightness=yes empty_block=yes present_or_validate=original_reader_validated stale_ID_no_earlier_mutation=yes pinned_completed_layer_buffers=bounded registry=no desktop_verified=no");
}
