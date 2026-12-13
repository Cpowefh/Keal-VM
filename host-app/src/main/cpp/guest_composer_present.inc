/* Owned output descriptors from real HWC2 present/getReleaseFences. No sync
 * file is ever synthesized. -1 is synchronous completion, not a parcelable FD:
 * the pinned original generated PresentFence/ReleaseFences.Layer codecs reject
 * negative FDs. Omit PresentFence for -1 and filter -1 release entries, while
 * still returning the real (possibly empty) ReleaseFences result on present. */
struct present_output {int present_fd;uint32_t count,query_calls;uint64_t ids[MAX_LAYERS];int fds[MAX_LAYERS];};
static void init_present_output(struct present_output *o){memset(o,0,sizeof(*o));o->present_fd=-1;for(unsigned i=0;i<MAX_LAYERS;i++)o->fds[i]=-1;}
static void free_present_output(struct present_output *o){
 /* Defensive unique-number close on HAL contract violations: aliases of the
  * SAME numeric FD must not close a subsequently reused descriptor twice. */
 if(o->present_fd>=0)close(o->present_fd);
 for(unsigned i=0;i<MAX_LAYERS;i++)if(o->fds[i]>=0){int duplicate=o->fds[i]==o->present_fd;for(unsigned j=0;j<i;j++)if(o->fds[i]==o->fds[j])duplicate=1;if(!duplicate)close(o->fds[i]);}
 init_present_output(o);
}
static int check_output_fence(int fd){
 if(fd== -1)return 0;if(fd< -1)return 6;
 struct sync_file_info info={0};int result;unsigned attempts=0;
 do result=ioctl(fd,SYNC_IOC_FILE_INFO,&info);while(result<0&&errno==EINTR&&++attempts<8);
 /* An error-signaled sync_file is still a REAL fence; export its error to the
  * consumer. Do not convert an error into fabricated successful completion. */
 if(result<0||info.status>1)return 6;
 int flags=fcntl(fd,F_GETFD);if(flags<0||fcntl(fd,F_SETFD,flags|FD_CLOEXEC))return 6;return 0;
}
static int collect_release_output(void *device,uint64_t display,
 int (*get)(void*,uint64_t,uint32_t*,uint64_t*,int*),
 int (*layer_exists)(void*,uint64_t),void *context,struct present_output *o){
 if(!get)return 8;int error=check_output_fence(o->present_fd);if(error)return error;
 uint32_t count=0;o->query_calls++;error=get(device,display,&count,NULL,NULL);if(error)return error>0&&error<=8?error:6;if(count>MAX_LAYERS)return 6;
 uint32_t actual=count;o->query_calls++;error=get(device,display,&actual,o->ids,o->fds);if(error)return error>0&&error<=8?error:6;
 if(actual>count)return 6;o->count=actual;
 /* Validate IDs, ownership and file types BEFORE publishing ANY payload. The
  * caller frees ALL fixed slots on failure, including partially filled calls. */
 for(unsigned i=0;i<actual;i++){
  if(!layer_exists(context,o->ids[i]))return 6;
  for(unsigned j=0;j<i;j++)if(o->ids[i]==o->ids[j])return 6;
  if(o->fds[i]>=0){if(o->fds[i]==o->present_fd)return 6;for(unsigned j=0;j<i;j++)if(o->fds[i]==o->fds[j])return 6;}
  error=check_output_fence(o->fds[i]);if(error)return error;
 }
 return 0;
}
static unsigned present_result_count(const struct present_output *o){return 1u+(o->present_fd>=0?1u:0u);}
#ifndef KEAL_VM_PRESENT_NO_CODEC
static binder_status_t write_present_outputs(AParcel *out,uint64_t display,const struct present_output *o){
 binder_status_t s=0;int32_t start=0;
 if(o->present_fd>=0){
  s=AParcel_writeInt32(out,1);if(!s)s=AParcel_writeInt32(out,3);if(!s)s=AParcel_writeInt32(out,1);if(!s)s=write_sized_begin(out,&start);
  if(!s)s=AParcel_writeInt64(out,(int64_t)display);if(!s)s=AParcel_writeParcelFileDescriptor(out,o->present_fd);if(!s)s=write_sized_end(out,start);
 }
 /* ReleaseFences is a real present result even if the CPU HAL returned no
  * asynchronous release descriptors. Its Layer.fence field is non-nullable. */
 unsigned positive=0;for(unsigned i=0;i<o->count;i++)if(o->fds[i]>=0)positive++;
 if(!s)s=AParcel_writeInt32(out,1);if(!s)s=AParcel_writeInt32(out,4);if(!s)s=AParcel_writeInt32(out,1);if(!s)s=write_sized_begin(out,&start);
 if(!s)s=AParcel_writeInt64(out,(int64_t)display);if(!s)s=AParcel_writeInt32(out,(int32_t)positive);
 for(unsigned i=0;i<o->count&&!s;i++)if(o->fds[i]>=0){
  s=AParcel_writeInt32(out,1);int32_t element=0;if(!s)s=write_sized_begin(out,&element);if(!s)s=AParcel_writeInt64(out,(int64_t)o->ids[i]);
  if(!s)s=AParcel_writeParcelFileDescriptor(out,o->fds[i]);if(!s)s=write_sized_end(out,element);
 }
 if(!s)s=write_sized_end(out,start);return s;
}
#endif
