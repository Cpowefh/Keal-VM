/* Actual completed Redroid buffers -> real HWC2 setLayerBuffer, local or
 * cross-process Binder. Original HWC dump is the state observer, no hooks or
 * fabricated C++ objects. The backend may legitimately choose CLIENT. */
#include <sys/stat.h>
static unsigned layer_buffer_dump_serial;
static int64_t buffer_layer;
static void write_layer_buffer(AParcel *in,int64_t id,const struct native_wire *handle,int slot,int fence,int test){
 layer_i32(in,1);int32_t layer=begin(in);layer_i64(in,id);layer_i32(in,0); /* cursor */
 layer_i32(in,1);int32_t buffer=begin(in);layer_i32(in,slot);layer_i32(in,handle?1:0);
 if(handle){int32_t native=begin(in);layer_i32(in,1);assert(AParcel_writeParcelFileDescriptor(in,handle->data[0])==0);layer_i32(in,8);for(unsigned i=1;i<=8;i++)layer_i32(in,test==1&&i==1?0:handle->data[i]);finish(in,native);}
 assert(AParcel_writeParcelFileDescriptor(in,fence)==0);finish(in,buffer);
 layer_i32(in,-1); /* damage absent */
 for(unsigned i=0;i<11;i++)layer_i32(in,0); /* blend/color/composition/dataspace/frame/alpha/sideband/crop/transform/visible/z; visible uses nullable -1 */
 /* Rewind visibleRegion's absent encoding from0(empty) is supported, so 0
  * above deliberately sends an actual empty visible region to original HWC. */
 layer_i32(in,-1);layer_i32(in,0);for(unsigned i=0;i<4;i++)layer_i32(in,-1);layer_i32(in,0);layer_i32(in,0);finish(in,layer);
}
static void buffer_command(AParcel *in,const struct native_wire *handle,int slot,int fence,int test){
 layer_i32(in,1);layer_i32(in,1);int32_t command=begin(in);layer_i64(in,(int64_t)aidl_display);layer_i32(in,test==2||test==3?2:1);
 write_layer_buffer(in,buffer_layer,handle,slot,fence,test);
 if(test==2||test==3)write_layer_buffer(in,test==2?buffer_layer+999999:buffer_layer,handle,slot,fence,0);
 layer_i32(in,-1);for(unsigned i=0;i<9;i++)layer_i32(in,0);finish(in,command);
}
static void send_buffer(const struct native_wire *handle,int slot,int fence,int test,int expected,int syntax_error){
 AParcel *in=NULL,*out=NULL;assert(AIBinder_prepareTransaction(client,&in)==0);buffer_command(in,handle,slot,fence,test);binder_status_t result=AIBinder_transact(client,5,&in,&out,0);
 if(syntax_error){assert(result==0);AStatus *status=NULL;assert(AParcel_readStatusHeader(out,&status)==0&&AStatus_getExceptionCode(status)==EX_SERVICE_SPECIFIC&&AStatus_getServiceSpecificError(status)==expected);AStatus_delete(status);}
 else {assert(result==0);AStatus *status=NULL;assert(AParcel_readStatusHeader(out,&status)==0&&AStatus_isOk(status));AStatus_delete(status);if(expected)assert_command_error(out,expected);else{int32_t count;assert(AParcel_readInt32(out,&count)==0&&count==0&&AParcel_getDataPosition(out)==AParcel_getDataSize(out));}}
 if(in)AParcel_delete(in);if(out)AParcel_delete(out);
}
static char *read_layer_dump(void){
 char path[4096];snprintf(path,sizeof(path),"%s/layer-buffer-observer-%u.dump",getenv("KEAL_VM_BOOT_LOG_DIR"),layer_buffer_dump_serial++);int fd=open(path,O_RDWR|O_CREAT|O_EXCL|O_CLOEXEC,0600);assert(fd>=0);assert(AIBinder_dump(client,fd,NULL,0)==0);off_t size=lseek(fd,0,SEEK_END);assert(size>0&&size<256*1024&&lseek(fd,0,SEEK_SET)==0);char *text=calloc((size_t)size+1,1);assert(text);full_read(fd,text,(size_t)size);close(fd);return text;
}
static void verify_buffer_dump(const struct native_wire *handle,unsigned used,unsigned active){
 char *text=read_layer_dump();struct stat source;assert(fstat(handle->data[0],&source)==0);char *at=text;unsigned seen=0,active_seen=0;
 while((at=strstr(at,"KEAL_VM_LAYER_BUFFER "))){unsigned long long layer,dev,ino;unsigned slot;int is_active,fd;void *wire;long long bytes;
  assert(sscanf(at,"KEAL_VM_LAYER_BUFFER layer=%llu slot=%u active=%d handle=%p fd=%d dev=%llu inode=%llu bytes=%lld",&layer,&slot,&is_active,&wire,&fd,&dev,&ino,&bytes)==8);assert(layer==(unsigned long long)buffer_layer&&slot<2&&dev==(unsigned long long)source.st_dev&&ino==(unsigned long long)source.st_ino&&bytes==source.st_size&&fd>=0);seen|=1u<<slot;
  if(is_active){char original[128];snprintf(original,sizeof(original),"  Buffer: %p",wire);assert(strstr(text,original));active_seen|=1u<<slot;}
  at++;
 }
 assert(seen==used&&active_seen==(1u<<active));free(text);
}
static void *dump_active_wire(void){
 char *text=read_layer_dump();char *at=text;void *wire=NULL;unsigned long long layer;unsigned slot;int active,fd;long long bytes;unsigned long long dev,ino;
 while((at=strstr(at,"KEAL_VM_LAYER_BUFFER "))){if(sscanf(at,"KEAL_VM_LAYER_BUFFER layer=%llu slot=%u active=%d handle=%p fd=%d dev=%llu inode=%llu bytes=%lld",&layer,&slot,&active,&wire,&fd,&dev,&ino,&bytes)==8&&active&&layer==(unsigned long long)buffer_layer){free(text);return wire;}at++;}
 free(text);return NULL;
}
static void test_layer_buffer_commands(const struct native_wire *handle){
 unsigned fd_base=count_entries("/proc/self/fd");AParcel *in=NULL;assert(AIBinder_prepareTransaction(client,&in)==0);layer_i64(in,(int64_t)aidl_display);layer_i32(in,2);AParcel *out=call(client,1,&in);assert(AParcel_readInt64(out,&buffer_layer)==0);AParcel_delete(out);
 /* Also exercise the last allowed layer slot, not just creation. */
 assert(AIBinder_prepareTransaction(client,&in)==0);layer_i64(in,(int64_t)aidl_display);layer_i32(in,65);
 out=call(client,1,&in);int64_t first=buffer_layer;assert(AParcel_readInt64(out,&buffer_layer)==0);AParcel_delete(out);
 send_buffer(handle,65,-1,0,4,1);send_buffer(NULL,64,-1,0,4,0);
 send_buffer(handle,64,-1,0,0,0);send_buffer(NULL,64,-1,0,0,0);
 char *last=read_layer_dump();assert(strstr(last," slot=64 active=1 "));free(last);
 assert(AIBinder_prepareTransaction(client,&in)==0);layer_i64(in,(int64_t)aidl_display);layer_i64(in,buffer_layer);out=call(client,3,&in);AParcel_delete(out);
 buffer_layer=first;assert(count_entries("/proc/self/fd")==fd_base);
 puts("GUEST_COMPOSER_LAST_LAYER_SLOT_OK cached=64 rejected=65 destroyed_fd_baseline=yes");
 /* Reject cached references to uninitialized or out-of-created-range slots,
  * malformed native handles, non-sync_file fences, stale IDs and duplicate
  * IDs before changing the first otherwise legitimate layer. */
 int pipefd[2];assert(pipe2(pipefd,O_CLOEXEC)==0);
 for(unsigned repeat=0;repeat<32;repeat++){
  send_buffer(NULL,0,-1,0,4,0);send_buffer(handle,2,-1,0,4,0);send_buffer(handle,0,-1,1,4,1);send_buffer(handle,0,pipefd[0],0,8,0);send_buffer(handle,0,-1,2,3,0);send_buffer(handle,0,-1,3,4,0);
 }
 close(pipefd[0]);close(pipefd[1]);send_buffer(NULL,0,-1,0,4,0);assert(count_entries("/proc/self/fd")==fd_base);
 send_buffer(handle,0,-1,0,0,0);verify_buffer_dump(handle,1,0);
 unsigned cached_baseline=count_entries("/proc/self/fd");
 for(unsigned cycle=0;cycle<64;cycle++){send_buffer(handle,0,-1,0,0,0);send_buffer(NULL,0,-1,0,0,0);assert(count_entries("/proc/self/fd")==cached_baseline);}verify_buffer_dump(handle,1,0);
 struct native_wire duplicate=*handle;duplicate.data[0]=fcntl(handle->data[0],F_DUPFD_CLOEXEC,0);assert(duplicate.data[0]>=0);send_buffer(&duplicate,1,-1,0,0,0);close(duplicate.data[0]);verify_buffer_dump(handle,3,1);send_buffer(NULL,0,-1,0,0,0);verify_buffer_dump(handle,3,0);
 /* Native target becomes owned by server/cache before producer closes its own
  * duplicate; no sender FD number is meaningful in the service process. */
 if(getenv("KEAL_VM_COMPOSER_REMOTE_TEST"))assert(count_entries("/proc/self/fd")==fd_base);else assert(count_entries("/proc/self/fd")==fd_base+2);
 /* The original adapter retains the handle pointer passed to setLayerBuffer; a
  * freed/reallocated slot store would let a stale retained pointer alias a
  * different layer's buffer. Destroy+recreate the same index and require the
  * active handle address and FD ownership to be identical and baseline exact. */
 void *stable=dump_active_wire();assert(stable);
 assert(AIBinder_prepareTransaction(client,&in)==0);layer_i64(in,(int64_t)aidl_display);layer_i64(in,buffer_layer);out=call(client,3,&in);AParcel_delete(out);
 assert(AIBinder_prepareTransaction(client,&in)==0);layer_i64(in,(int64_t)aidl_display);layer_i32(in,2);out=call(client,1,&in);assert(AParcel_readInt64(out,&buffer_layer)==0);AParcel_delete(out);
 send_buffer(handle,0,-1,0,0,0);verify_buffer_dump(handle,1,0);assert(dump_active_wire()==stable);
 /* Exactly one cached slot is live again; remote mode keeps it in the service. */
 if(getenv("KEAL_VM_COMPOSER_REMOTE_TEST"))assert(count_entries("/proc/self/fd")==fd_base);else assert(count_entries("/proc/self/fd")==fd_base+1);
 assert(AIBinder_prepareTransaction(client,&in)==0);layer_i64(in,(int64_t)aidl_display);layer_i64(in,buffer_layer);out=call(client,3,&in);AParcel_delete(out);char *text=read_layer_dump();assert(!strstr(text,"KEAL_VM_LAYER_BUFFER "));free(text);assert(count_entries("/proc/self/fd")==fd_base);
 send_buffer(NULL,0,-1,0,3,0); /* actual retired layer must stay invalid */
 printf("GUEST_COMPOSER_LAYER_BUFFER_COMMANDS_OK real_setLayerBuffer=yes original_HWC_dump_handle_matches=yes real_native_FD_dev_inode=yes created_slots=2 cached_slot_reuse=yes replacement_cycles=64 negative_commands=192 stale_ID_no_earlier_cache=yes actual_destroy_frees_all_slots=yes exact_FD_baseline=yes remote=%s acquire_fence_policy=bounded_real_sync_file_wait HAL_registry=no desktop_verified=no\n",getenv("KEAL_VM_COMPOSER_REMOTE_TEST")?"yes":"no");
}
