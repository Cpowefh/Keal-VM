/* White-box bounded protocol unit fixture, NOT Android/desktop verification.
 * Actual production broker implementation; real socketpairs for acknowledgments
 * and work routing. Unit node cookies are never executed as C++ interfaces. */
#define main keal_vm_broker_original_entry
#include "../host-app/src/main/cpp/private_binder_broker.c"
#undef main
#include <assert.h>
#include <dirent.h>
static int peers[4];static unsigned tests;static int cookie_storage;
static void acknowledge_owner(void){
 for(uint32_t id=1;id<PB_NODES;id++)if(nodes[id].used==1&&nodes[id].owner==0){
  for(unsigned kind=0;kind<2;kind++)if(kind?nodes[id].pending_strong:nodes[id].pending_weak){struct pb_message *m=calloc(1,sizeof(*m));assert(m);pb_init(m,PB_REF);m->code=kind?BC_ACQUIRE_DONE:BC_INCREFS_DONE;m->ptr=nodes[id].ptr;m->cookie=nodes[id].cookie;handle(0,m);assert(!pb_recv(peers[0],m,0)&&m->op==PB_ACK&&!m->status);free(m);}
 }
}
static void clean_events(void){acknowledge_owner();for(unsigned i=0;i<4;i++){discard(&connections[i].first,&connections[i].last);discard(&processes[i].first,&processes[i].last);}}
static void setup(void){
 for(unsigned i=0;i<PB_CLIENTS;i++)connections[i].fd=-1;
 for(unsigned i=0;i<4;i++){int pair[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,pair));connections[i].fd=pair[0];peers[i]=pair[1];connections[i].process=(int)i;connections[i].hello=1;processes[i].used=1;processes[i].pid=getpid();processes[i].uid=getuid();processes[i].control=-1;}
}
static uint32_t make_node(void){uint32_t id=local_node(0,(uintptr_t)&cookie_storage,(uintptr_t)&cookie_storage,FLAT_BINDER_FLAG_ACCEPTS_FDS);assert(id!=UINT32_MAX);return id;}
static void message(struct pb_message *m,uint32_t id,int weak){if(!nodes[id].used)assert(make_node()==id);event_init(m,BR_REPLY);assert(!object(m,id));if(weak){struct flat_binder_object o;memcpy(&o,m->data,sizeof(o));o.hdr.type=BINDER_TYPE_WEAK_HANDLE;memcpy(m->data,&o,sizeof(o));}}
static void ref(int process,uint32_t command,uint32_t handle_id){struct pb_message *m=calloc(1,sizeof(*m));assert(m);pb_init(m,PB_REF);m->code=command;m->target=handle_id;handle(process,m);assert(!pb_recv(peers[process],m,0)&&m->op==PB_ACK&&!m->status);free(m);}
static unsigned fd_count(void){DIR *d=opendir("/proc/self/fd");assert(d);unsigned n=0;while(readdir(d))n++;closedir(d);return n;}
int main(void){
 setup();unsigned fds=fd_count();uint32_t id=make_node();struct pb_message *m=calloc(1,sizeof(*m)),*next=calloc(1,sizeof(*next));assert(m&&next);
 message(m,id,0);assert(!attach_lease(m,1)&&nodes[id].holds==1&&nodes[id].weak_holds==0);uint64_t token=m->buffer_token;
 assert(pop(&connections[0].first,&connections[0].last,next)&&next->event==BR_INCREFS);assert(pop(&connections[0].first,&connections[0].last,next)&&next->event==BR_ACQUIRE);acknowledge_owner();tests+=2;
 assert(retire_lease(token,2)==EACCES&&nodes[id].holds==1);tests++;
 assert(!objects_out(1,m));struct flat_binder_object translated;memcpy(&translated,m->data,sizeof(translated));uint32_t h=translated.handle;
 ref(1,BC_INCREFS,h);ref(1,BC_ACQUIRE,h);assert(nodes[id].holds==2&&nodes[id].weak_holds==1);
 assert(!retire_lease(token,1)&&nodes[id].holds==1);assert(retire_lease(token,1)==ENOENT&&nodes[id].holds==1);tests+=2;
 ref(1,BC_RELEASE,h);assert(nodes[id].holds==0&&nodes[id].weak_holds==1);ref(1,BC_DECREFS,h);assert(nodes[id].weak_holds==0);tests+=2;clean_events();
 message(m,id,1);assert(!attach_lease(m,1)&&nodes[id].holds==0&&nodes[id].weak_holds==1);token=m->buffer_token;
 assert(pop(&connections[0].first,&connections[0].last,next)&&next->event==BR_INCREFS&&!connections[0].first);assert(!retire_lease(token,1)&&!nodes[id].weak_holds);tests+=2;clean_events();
 message(m,id,1);assert(!attach_lease(m,1));token=m->buffer_token;message(next,id,0);assert(!attach_lease(next,2));uint64_t strong=next->buffer_token;assert(nodes[id].holds==1&&nodes[id].weak_holds==1);assert(!retire_lease(token,1)&&nodes[id].holds==1);assert(!retire_lease(strong,2)&&nodes[id].holds==0);tests+=3;clean_events();
 for(unsigned i=0;i<PB_BUFFER_LEASES;i++){message(m,id,0);assert(!attach_lease(m,1));}assert(nodes[id].holds==PB_BUFFER_LEASES);message(m,id,0);assert(attach_lease(m,1)==-1&&nodes[id].holds==PB_BUFFER_LEASES);retire_process_leases(1);assert(!nodes[id].holds);tests+=PB_BUFFER_LEASES+2;clean_events();
 message(m,id,0);assert(!attach_lease(m,1)&&!to_process(1,m));assert(nodes[id].holds==1);discard(&processes[1].first,&processes[1].last);assert(!nodes[id].holds);tests++;clean_events();
 message(m,id,0);assert(!attach_lease(m,1));assert(to_thread(-1,m)==-1&&!nodes[id].holds);tests++;clean_events();
 /* Unrelated release work must NOT be stolen by a nonlooper VSync caller. */
 connections[0].waiting=1;connections[0].sync=1;connections[3].process=0;connections[3].looper=1;connections[3].waiting=1;
 event_init(m,BR_RELEASE);assert(!to_process(0,m));assert(pb_recv(peers[0],next,MSG_DONTWAIT)==-1&&(errno==EAGAIN||errno==EWOULDBLOCK));assert(!pb_recv(peers[3],next,0)&&next->event==BR_RELEASE);tests++;
 /* Actual nested call-chain selection, including A->B->C->A. */
 connections[0].waiting=0;connections[0].sync=0;connections[3].waiting=0;connections[3].process=3;
 calls[0]=(struct call){.used=1,.caller=0,.callee=1,.callee_connection=1,.id=1};calls[1]=(struct call){.used=1,.caller=1,.callee=2,.callee_connection=2,.id=2,.parent=1};assert(incoming_call(2)==2&&nested_recipient(2,0)==0&&nested_recipient(2,1)==1&&nested_recipient(2,3)==-1);tests+=4;memset(calls,0,sizeof(calls));
 /* A dead recipient retires its in-flight buffers even without FREE_BUFFER. */
 message(m,id,0);assert(!attach_lease(m,2)&&nodes[id].holds==1);close_connection(2);close(peers[2]);peers[2]=-1;assert(!nodes[id].holds);tests++;clean_events();
 /* More object lifetimes than the entire node table: retirement is real,
  * not a monotonically leaking slot or stale remote-handle alias. */
 for(unsigned cycle=0;cycle<PB_NODES+16;cycle++){
  id=make_node();message(m,id,0);assert(!attach_lease(m,1));token=m->buffer_token;acknowledge_owner();assert(!objects_out(1,m));memcpy(&translated,m->data,sizeof(translated));h=translated.handle;
  ref(1,BC_INCREFS,h);ref(1,BC_ACQUIRE,h);assert(!retire_lease(token,1));ref(1,BC_RELEASE,h);ref(1,BC_DECREFS,h);assert(!nodes[id].used&&processes[1].handles[h]==0&&node_for_handle(1,h)==UINT32_MAX);clean_events();tests++;
 }
 id=make_node();message(m,id,0);assert(!attach_lease(m,1));token=m->buffer_token;acknowledge_owner();assert(!objects_out(1,m));memcpy(&translated,m->data,sizeof(translated));h=translated.handle;ref(1,BC_INCREFS,h);ref(1,BC_ACQUIRE,h);assert(!retire_lease(token,1));close_connection(0);close(peers[0]);peers[0]=-1;assert(nodes[id].used==2);ref(1,BC_RELEASE,h);ref(1,BC_DECREFS,h);assert(!nodes[id].used&&node_for_handle(1,h)==UINT32_MAX);tests++;
 free(m);free(next);for(unsigned i=0;i<4;i++){if(connections[i].fd>=0)close(connections[i].fd);if(peers[i]>=0)close(peers[i]);}assert(fd_count()+8==fds);printf("PRIVATE_BINDER_BUFFER_LEASE_UNIT_OK acquisition_acknowledgments=real_protocol cases=%u node_table_recycles_beyond_capacity=yes stale_handle_never_context_manager=yes owner_checks=yes double_free_refused=yes weak_not_promoted=yes capacity=1024 queue_discard_and_actual_recipient_close=yes nested_chain=yes unrelated_worker_ref_work_refused=yes unit_fixture=yes desktop_verified=no\n",tests);return 0;
}
