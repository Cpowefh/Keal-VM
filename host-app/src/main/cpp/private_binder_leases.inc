/* Kernel-style parcel-buffer ownership for the private Binder transport.
 * An ephemeral Binder written into a reply must remain alive while its peer
 * decodes it, even if no service/global variable retains it. Real node refs
 * are retired by BC_FREE_BUFFER (or actual process/queue teardown), never by
 * timeout or a fabricated acquire. Tokens are private process-owned leases.
 */
#define PB_BUFFER_LEASES 1024
struct buffer_lease {uint64_t token;int process;uint32_t count;uint32_t ids[PB_OBJECTS];unsigned char weak[PB_OBJECTS];};
static struct buffer_lease buffer_leases[PB_BUFFER_LEASES];
static uint64_t next_buffer_token=1;
static int retire_lease(uint64_t token,int owner){
 if(!token)return 0;
 for(unsigned i=0;i<PB_BUFFER_LEASES;i++)if(buffer_leases[i].token==token){
  struct buffer_lease *lease=&buffer_leases[i];if(owner>=0&&lease->process!=owner)return EACCES;
  if(trace_refs)fprintf(stderr,"PB_LEASE_FREE token=%llu recipient=%d count=%u\n",(unsigned long long)token,processes[lease->process].pid,lease->count);
  uint32_t count=lease->count;lease->token=0;lease->count=0;
  for(uint32_t j=0;j<count;j++){if(lease->weak[j])hold_weak_node(lease->ids[j],0);else hold_node(lease->ids[j],0);}return 0;
 }
 return ENOENT;
}
static int attach_lease(struct pb_message *m,int recipient){
 if(m->buffer_token||recipient<0||recipient>=PB_CLIENTS||!processes[recipient].used)return -1;
 uint32_t count=0,ids[PB_OBJECTS];unsigned char weak[PB_OBJECTS];
 for(uint32_t i=0;i<m->objects;i++){
  uint64_t off=m->offsets[i];if(off>m->size||m->size-off<sizeof(struct flat_binder_object))return -1;
  struct flat_binder_object object;memcpy(&object,m->data+off,sizeof(object));
  if(object.hdr.type!=BINDER_TYPE_HANDLE&&object.hdr.type!=BINDER_TYPE_WEAK_HANDLE)continue;
  uint32_t id=object.handle;if(!id)continue;if(id>=PB_NODES||nodes[id].used!=1)return -1;
  ids[count]=id;weak[count]=object.hdr.type==BINDER_TYPE_WEAK_HANDLE;count++;
 }
 if(!count)return 0;
 unsigned slot=PB_BUFFER_LEASES;for(unsigned i=0;i<PB_BUFFER_LEASES;i++)if(!buffer_leases[i].token){slot=i;break;}
 if(slot==PB_BUFFER_LEASES||!next_buffer_token){errno=ENOSPC;return -1;}
 struct buffer_lease *lease=&buffer_leases[slot];lease->token=next_buffer_token++;lease->process=recipient;lease->count=count;
 memcpy(lease->ids,ids,count*sizeof(ids[0]));memcpy(lease->weak,weak,count);m->buffer_token=lease->token;
 if(trace_refs)fprintf(stderr,"PB_LEASE_ATTACH token=%llu recipient=%d count=%u\n",(unsigned long long)lease->token,processes[recipient].pid,count);
 for(uint32_t i=0;i<count;i++){if(weak[i])hold_weak_node(ids[i],1);else hold_node(ids[i],1);}return 0;
}
static void retire_process_leases(int process){for(unsigned i=0;i<PB_BUFFER_LEASES;i++)if(buffer_leases[i].token&&buffer_leases[i].process==process)(void)retire_lease(buffer_leases[i].token,process);}
