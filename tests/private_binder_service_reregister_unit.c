/* White-box unit fixture for service re-registration node ownership.
 * Uses the actual production broker and its real service-manager parcel
 * encoding. No Android/desktop/App-UID verification is claimed. */
#define main keal_vm_broker_original_entry
#include "../host-app/src/main/cpp/private_binder_broker.c"
#undef main
#include <assert.h>
static int peers[2],cookie_a,cookie_b;static unsigned tests;
static void setup(void){
 for(unsigned i=0;i<PB_CLIENTS;i++)connections[i].fd=-1;
 for(unsigned i=0;i<2;i++){int pair[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,pair));connections[i].fd=pair[0];peers[i]=pair[1];connections[i].process=(int)i;connections[i].hello=1;processes[i].used=1;processes[i].pid=getpid()+1+i;processes[i].uid=getuid();processes[i].control=-1;}
}
static uint32_t local(int process,uint64_t cookie){
 uint32_t id=local_node(connections[process].fd,0,cookie,0);assert(id!=UINT32_MAX);return id;
}
/* Same parcel layout the real client sends: descriptor, name, binder object,
 * isolated flag and priority. */
static int add(int process,const char *name,uint32_t id){
 struct pb_message m,reply;event_init(&m,PB_TX);event_init(&reply,BR_REPLY);m.code=4;m.transaction=1;
 assert(!string16(&m,"android.os.IServiceManager"));assert(!string16(&m,name));assert(!object(&m,id));
 assert(!put32(&m,0));assert(!put32(&m,0));int result=manager(process,&m,&reply);discard(&connections[process].first,&connections[process].last);return result;
}
/* The original client acknowledges ACQUIRE/INCREFS with *_DONE. Only then may
 * the broker consider an unreferenced node reapable. */
static void acknowledge(void){
 for(uint32_t id=1;id<PB_NODES;id++)if(nodes[id].used==1&&nodes[id].owner==0){
  for(unsigned kind=0;kind<2;kind++)if(kind?nodes[id].pending_strong:nodes[id].pending_weak){
   struct pb_message *m=calloc(1,sizeof(*m));assert(m);pb_init(m,PB_REF);m->code=kind?BC_ACQUIRE_DONE:BC_INCREFS_DONE;
   m->ptr=nodes[id].ptr;m->cookie=nodes[id].cookie;handle(0,m);assert(!pb_recv(peers[0],m,0)&&m->op==PB_ACK&&!m->status);free(m);}
 }
 discard(&connections[0].first,&connections[0].last);discard(&processes[0].first,&processes[0].last);
}
int main(void){
 setup();
 uint32_t first=local(0,(uintptr_t)&cookie_a);
 assert(!add(0,"activity",first));acknowledge();tests++;
 struct service *s=find_service("activity");assert(s&&s->node==first&&nodes[first].used==1&&nodes[first].holds>=1);tests++;
 /* Re-registering the SAME node must not retire it before re-acquiring it. */
 assert(!add(0,"activity",first));acknowledge();tests++;
 assert(find_service("activity")==s&&s->node==first&&nodes[first].used==1&&nodes[first].holds>=1);tests++;
 /* A genuine replacement must move the name to a live, distinct node. */
 uint32_t second=local(0,(uintptr_t)&cookie_b);assert(second!=first);
 assert(!add(0,"activity",second));acknowledge();tests++;
 assert(find_service("activity")->node==second&&nodes[second].used==1);tests++;
 /* A different process may not take over an owned name. */
 uint32_t foreign=local(1,(uintptr_t)&cookie_b);
 assert(add(1,"activity",foreign)==-1);tests++;
 assert(find_service("activity")->owner==0&&find_service("activity")->node==second);tests++;
 printf("PRIVATE_BINDER_SERVICE_REREGISTER_UNIT_OK cases=%u same_node_kept=yes replacement_node_distinct=yes name_steal_refused=yes unit_fixture=yes desktop_verified=no\n",tests);return 0;
}
