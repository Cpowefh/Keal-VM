/* Original bounded private Binder broker. Unix sockets, no /dev/binder access.
 * The initial compatibility subset supports ordinary binder objects and calls;
 * flat descriptor objects use SCM_RIGHTS. Scatter/gather is unsupported.
 */
#define _GNU_SOURCE 1
#include "private_binder.h"
#include "guest_property_service.h"
#include <linux/android/binder.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>
#include <sys/prctl.h>

#include "guest_health_manifest.h"

struct event {struct pb_message message;struct event *next;};
struct process {int used,pid,uid,control,max_threads,notified,spawn_requested,spawn_registered;uint32_t handles[PB_HANDLES];unsigned refs[PB_HANDLES],weak_refs[PB_HANDLES];struct event *first,*last;};
struct connection {int fd,process,hello,waiting,looper,sync,registered;struct event *first,*last;};
struct node {int used,owner,ref_connection;uint64_t ptr,cookie;unsigned holds,weak_holds,weak_announced,strong_announced,pending_weak,pending_strong;uint32_t stability,flags;};
struct call {int used,caller,callee,callee_connection;uint64_t id,parent;uint32_t flags;};
struct service {int used;char name[256];uint32_t node;int owner,priority;};
struct subscription {int used,process;char name[256];uint32_t callback;};
struct death {int used,process;uint32_t node;uint64_t cookie;};
static struct process processes[PB_CLIENTS];
static struct connection connections[PB_CLIENTS];
static struct node nodes[PB_NODES];
static struct call calls[PB_PENDING];
static struct service services[PB_SERVICES];
static struct subscription subscriptions[PB_SERVICES];
static struct death deaths[PB_HANDLES];
static uint64_t next_call=1;
static unsigned queued;
static int trace_refs;
static char expected_token[PB_TOKEN+1];
static int expected_uid;
static unsigned char parcel_header[32];static size_t parcel_header_size;

static void flush_process(int process);
static int retire_lease(uint64_t token,int owner);
static void hold_node(uint32_t id,int add);
static void hold_weak_node(uint32_t id,int add);
static void reap_node(uint32_t id);
static void event_init(struct pb_message *m,uint32_t event){pb_init(m,PB_EVENT);m->event=event;}
static int queue(struct event **first,struct event **last,struct pb_message *m){
 if(queued>=PB_QUEUE_LIMIT){fprintf(stderr,"PRIVATE_QUEUE_FULL event=0x%x queued=%u limit=%u\n",m->event,queued,PB_QUEUE_LIMIT);(void)retire_lease(m->buffer_token,-1);m->buffer_token=0;pb_close_owned(m);errno=ENOSPC;return -1;}
 struct event *e=malloc(sizeof(*e));if(!e){(void)retire_lease(m->buffer_token,-1);m->buffer_token=0;pb_close_owned(m);return -1;}e->message=*m;e->next=NULL;m->fd_owned=0;
 if(*last)(*last)->next=e;else *first=e;*last=e;queued++;return 0;
}
static int pop(struct event **first,struct event **last,struct pb_message *m){
 if(!*first)return 0;struct event *e=*first;*m=e->message;*first=e->next;if(!*first)*last=NULL;free(e);queued--;return 1;
}
static void discard(struct event **first,struct event **last){
 struct pb_message *message=malloc(sizeof(*message));if(!message)abort();
 while(pop(first,last,message)){(void)retire_lease(message->buffer_token,-1);pb_close_owned(message);}free(message);
}
static int to_thread(int c,struct pb_message *m){
 if(c<0||c>=PB_CLIENTS||connections[c].fd<0){(void)retire_lease(m->buffer_token,-1);pb_close_owned(m);return -1;}
 int ret=queue(&connections[c].first,&connections[c].last,m);
 if(ret)shutdown(connections[c].fd,SHUT_RDWR);
 else flush_process(connections[c].process);
 return ret;
}
static int to_process(int p,struct pb_message *m){
 if(p<0||p>=PB_CLIENTS||!processes[p].used){(void)retire_lease(m->buffer_token,-1);pb_close_owned(m);return -1;}
 int ret=queue(&processes[p].first,&processes[p].last,m);flush_process(p);return ret;
}
static void simple(int c,uint32_t event){struct pb_message m;event_init(&m,event);to_thread(c,&m);}
static uint32_t handle_for(int p,uint32_t id){
 if(!id)return 0;
 for(uint32_t i=1;i<PB_HANDLES;i++)if(processes[p].handles[i]==id)return i;
 for(uint32_t i=1;i<PB_HANDLES;i++)if(!processes[p].handles[i]){processes[p].handles[i]=id;return i;}
 return UINT32_MAX;
}
static uint32_t node_for_handle(int p,uint32_t handle){if(handle>=PB_HANDLES)return UINT32_MAX;if(!handle)return 0;uint32_t node=processes[p].handles[handle];return node?node:UINT32_MAX;}
static uint32_t local_node(int c,uint64_t ptr,uint64_t cookie,uint32_t flags){
 int p=connections[c].process;
 for(uint32_t i=1;i<PB_NODES;i++)if(nodes[i].used==1&&nodes[i].owner==p&&nodes[i].ptr==ptr&&nodes[i].cookie==cookie){nodes[i].ref_connection=c;return i;}
 for(uint32_t i=1;i<PB_NODES;i++)if(!nodes[i].used){nodes[i]=(struct node){.used=1,.owner=p,.ref_connection=c,.ptr=ptr,.cookie=cookie,.flags=flags};return i;}
 return UINT32_MAX;
}
static void node_event(struct node *node,uint32_t event){
 struct pb_message m;event_init(&m,event);m.ptr=node->ptr;m.cookie=node->cookie;
 int c=node->ref_connection;
 /* New local object exports must be acquired on the exporting thread BEFORE
  * that thread's TRANSACTION_COMPLETE lets its temporary Parcel go away.
  * Unrelated RELEASE/DECREFS belong to the idle registered looper pool, not a
  * vsync/callback caller which will stop issuing Binder reads after disabling
  * callbacks. Otherwise original libbinder's deferred derefs can stick there. */
 if((event==BR_INCREFS||event==BR_ACQUIRE)&&c>=0&&c<PB_CLIENTS&&connections[c].fd>=0&&connections[c].process==node->owner)to_thread(c,&m);
 else to_process(node->owner,&m);
}
static void reconcile_node(struct node *n){
 unsigned weak_needed=n->holds||n->weak_holds;
 if(n->used!=1){reap_node((uint32_t)(n-nodes));return;}
 if(weak_needed&&!n->weak_announced){n->weak_announced=1;n->pending_weak=1;node_event(n,BR_INCREFS);}
 if(n->holds&&!n->strong_announced){n->strong_announced=1;n->pending_strong=1;node_event(n,BR_ACQUIRE);}
 /* A recipient may close/die before the exporting owner reads its acquisition
  * notifications. Never race a RELEASE on another looper against an unhandled
  * ACQUIRE. Original *_DONE messages are the actual owner acknowledgement. */
 if(!n->holds&&n->strong_announced&&!n->pending_strong){n->strong_announced=0;node_event(n,BR_RELEASE);}
 if(!weak_needed&&n->weak_announced&&!n->pending_weak&&!n->pending_strong&&!n->strong_announced){n->weak_announced=0;node_event(n,BR_DECREFS);}
 reap_node((uint32_t)(n-nodes));
}
static void hold_node(uint32_t id,int add){
 if(!id||id>=PB_NODES||!nodes[id].used)return;struct node *n=&nodes[id];unsigned old=n->holds;
 if(add)n->holds++;else if(n->holds)n->holds--;
 if(trace_refs)fprintf(stderr,"PB_REF_TRACE node=%u owner=%d strong=%u->%u weak=%u\n",id,processes[n->owner].pid,old,n->holds,n->weak_holds);reconcile_node(n);
}
static void hold_weak_node(uint32_t id,int add){
 if(!id||id>=PB_NODES||!nodes[id].used)return;struct node *n=&nodes[id];
 if(add)n->weak_holds++;else if(n->weak_holds)n->weak_holds--;reconcile_node(n);
}
static int acknowledge_node(int owner,const struct pb_message *message){
 for(uint32_t id=1;id<PB_NODES;id++)if(nodes[id].used==1&&nodes[id].owner==owner&&nodes[id].ptr==message->ptr&&nodes[id].cookie==message->cookie){
  struct node *n=&nodes[id];unsigned *pending=message->code==BC_ACQUIRE_DONE?&n->pending_strong:&n->pending_weak;
  if(!*pending)return EINVAL;*pending=0;reconcile_node(n);return 0;
 }
 return ENOENT;
}
#include "private_binder_leases.inc"
static void reap_node(uint32_t id){
 if(!id||id>=PB_NODES)return;struct node *n=&nodes[id];if(!n->used||n->holds||n->weak_holds)return;
 if(n->used==1&&(n->pending_weak||n->pending_strong||n->weak_announced||n->strong_announced))return;
 for(unsigned i=0;i<PB_HANDLES;i++)if(deaths[i].used&&deaths[i].node==id)return;
 /* A published service table entry is an ownership root: never recycle its
  * node while the name still points at it, or the next registration silently
  * reuses the slot and a later lookup returns the wrong live object. */
 for(int i=0;i<PB_SERVICES;i++)if(services[i].used&&services[i].node==id)return;
 for(unsigned p=0;p<PB_CLIENTS;p++)if(processes[p].used)for(unsigned h=1;h<PB_HANDLES;h++)if(processes[p].handles[h]==id){
  /* Counts are the ownership source of truth; do not recycle an alias while
   * an actual peer still owns it, even if a future invariant regresses. */
  if(processes[p].refs[h]||processes[p].weak_refs[h])return;
 }
 for(unsigned p=0;p<PB_CLIENTS;p++)if(processes[p].used)for(unsigned h=1;h<PB_HANDLES;h++)if(processes[p].handles[h]==id)processes[p].handles[h]=0;
 if(trace_refs)fprintf(stderr,"PB_NODE_RETIRED node=%u owner_pid=%d actual_refs=0\n",id,processes[n->owner].pid);memset(n,0,sizeof(*n));
}
/* Canonical form in broker memory: HANDLE.value is a broker node id. */
static int objects_in(int c,struct pb_message *m){
 int p=connections[c].process;
 if(pb_check_fd_objects(m))return -1;
 for(uint32_t i=0;i<m->objects;i++){
  uint64_t off=m->offsets[i];
  struct flat_binder_object o;memcpy(&o,m->data+off,sizeof(o));uint32_t id;
  if(o.hdr.type==BINDER_TYPE_BINDER||o.hdr.type==BINDER_TYPE_WEAK_BINDER){
   if(!o.binder&&!o.cookie)continue;
   id=local_node(c,o.binder,o.cookie,o.flags);
   if(id!=UINT32_MAX){
    if(m->size-off<sizeof(o)+4)return -1;
    memcpy(&nodes[id].stability,m->data+off+sizeof(o),4);
   }
  }else if(o.hdr.type==BINDER_TYPE_HANDLE||o.hdr.type==BINDER_TYPE_WEAK_HANDLE){id=node_for_handle(p,o.handle);}
  else if(o.hdr.type==BINDER_TYPE_FD)continue;
  else {fprintf(stderr,"PRIVATE_BINDER_UNSUPPORTED object_type=0x%x\n",o.hdr.type);return -1;}
  if(id==UINT32_MAX||id>=PB_NODES||(id&&nodes[id].used!=1))return -1;
  int weak=o.hdr.type==BINDER_TYPE_WEAK_BINDER||o.hdr.type==BINDER_TYPE_WEAK_HANDLE;
  memset(&o,0,sizeof(o));o.hdr.type=weak?BINDER_TYPE_WEAK_HANDLE:BINDER_TYPE_HANDLE;o.handle=id;
  memcpy(m->data+off,&o,sizeof(o));
 }
 return 0;
}
static int objects_out(int p,struct pb_message *m){
 for(uint32_t i=0;i<m->objects;i++){
  uint64_t off=m->offsets[i];if(off>m->size||m->size-off<sizeof(struct flat_binder_object))return -1;
  struct flat_binder_object o;memcpy(&o,m->data+off,sizeof(o));
  if((o.hdr.type==BINDER_TYPE_BINDER||o.hdr.type==BINDER_TYPE_WEAK_BINDER)&&!o.binder&&!o.cookie)continue;
  if(o.hdr.type==BINDER_TYPE_FD)continue;
  uint32_t id=o.handle;int weak=o.hdr.type==BINDER_TYPE_WEAK_HANDLE;
  if(id>=PB_NODES||(id&&nodes[id].used!=1))return -1;
  memset(&o,0,sizeof(o));
  if(id&&nodes[id].owner==p){o.hdr.type=weak?BINDER_TYPE_WEAK_BINDER:BINDER_TYPE_BINDER;o.binder=nodes[id].ptr;o.cookie=nodes[id].cookie;o.flags=nodes[id].flags;}
  else {o.hdr.type=weak?BINDER_TYPE_WEAK_HANDLE:BINDER_TYPE_HANDLE;o.handle=handle_for(p,id);if(o.handle==UINT32_MAX)return -1;}
  memcpy(m->data+off,&o,sizeof(o));
 }
 return 0;
}
static void flush_process(int p){
 if(p<0||p>=PB_CLIENTS||!processes[p].used)return;
 struct process *proc=&processes[p];
 for(int i=0;i<PB_CLIENTS;i++){
  struct connection *c=&connections[i];if(c->fd<0||c->process!=p||!c->waiting)continue;
  struct pb_message m;int have=0;
  have=pop(&c->first,&c->last,&m);
  if(!have&&c->looper&&!c->sync)have=pop(&proc->first,&proc->last,&m);
  if(have){
   /* Like the kernel, ask an ORIGINAL libbinder looper to create a worker
    * before handing it the last available inbound transaction. Otherwise a
    * synchronous permission/service wait occupies the only worker forever,
    * and real VSync one-way traffic exhausts unrelated callers' queues.
    * Spawn notifications are bounded by configured kernel-worker allowance;
    * only actual BC_REGISTER_LOOPER consumes that allowance. */
   if(m.event==BR_TRANSACTION&&c->looper&&!c->sync&&!proc->spawn_requested&&proc->spawn_registered<proc->max_threads){
    int other_idle=0;for(int j=0;j<PB_CLIENTS;j++)if(j!=i&&connections[j].fd>=0&&connections[j].process==p&&connections[j].looper&&connections[j].waiting&&!connections[j].sync)other_idle++;
    if(!other_idle&&queued<PB_QUEUE_LIMIT){
     struct event *deferred=malloc(sizeof(*deferred));
     if(deferred){deferred->message=m;deferred->next=c->first;c->first=deferred;if(!c->last)c->last=deferred;queued++;event_init(&m,BR_SPAWN_LOOPER);proc->spawn_requested=1;fprintf(stderr,"PRIVATE_LOOPER_SPAWN_REQUEST peer_pid=%d registered=%d max=%d queued=%u\n",proc->pid,proc->spawn_registered,proc->max_threads,queued);}
    }
   }
   c->waiting=0;
   if(objects_out(p,&m)){
    uint64_t transaction=m.transaction;
    uint32_t failed=m.event;
    (void)retire_lease(m.buffer_token,-1);
    pb_close_owned(&m);
    event_init(&m,failed==BR_REPLY?BR_FAILED_REPLY:BR_NOOP);
    if(failed==BR_TRANSACTION){
     for(int j=0;j<PB_PENDING;j++){
      if(!calls[j].used||calls[j].id!=transaction)continue;
      int caller=calls[j].caller;
      calls[j].used=0;
      if(caller>=0){
       if(connections[caller].sync)connections[caller].sync--;
       simple(caller,BR_FAILED_REPLY);
      }
      break;
     }
    }
   }
   if(m.event==BR_TRANSACTION&&!(m.flags&TF_ONE_WAY))for(int j=0;j<PB_PENDING;j++)if(calls[j].used&&calls[j].id==m.transaction){calls[j].callee_connection=i;break;}
   if(pb_send(c->fd,&m)){fprintf(stderr,"PRIVATE_EVENT_SEND_FAILED peer_pid=%d event=0x%x errno=%d queued=%u\n",proc->pid,m.event,errno,queued);(void)retire_lease(m.buffer_token,-1);shutdown(c->fd,SHUT_RDWR);}
   pb_close_owned(&m);
  }
 }
 /* Original setupPolling()/handlePolledCommands() waits on the driver fd
  * between reads, not on our TLS transport socket. Thread-owned commands
  * (including a deferred transaction after BR_SPAWN_LOOPER) remain real work
  * after the process queue empties. Keep the control readiness hint armed for
  * an eligible polling looper as well; never move its replies to another thread. */
 int poll_work=proc->first!=NULL;
 if(!poll_work)for(int i=0;i<PB_CLIENTS;i++){
  struct connection *c=&connections[i];
  if(c->fd>=0&&c->process==p&&c->looper&&!c->sync&&c->first){poll_work=1;break;}
 }
 if(poll_work&&!proc->notified&&proc->control>=0){struct pb_message n;pb_init(&n,PB_NOTIFY);if(!pb_send(proc->control,&n))proc->notified=1;}
 if(!poll_work)proc->notified=0;
}
/* Synchronous nested callbacks follow the actual Binder call chain, not a
 * random waiting thread. This permits A->B->C->A even with one looper per
 * process, without delivering unrelated process work to callback workers. */
static uint64_t incoming_call(int connection){uint64_t newest=0;for(int i=0;i<PB_PENDING;i++)if(calls[i].used&&calls[i].callee_connection==connection&&calls[i].id>newest)newest=calls[i].id;return newest;}
static int nested_recipient(uint64_t parent,int process){
 for(unsigned depth=0;parent&&depth<PB_PENDING;depth++){
  struct call *call=NULL;for(int i=0;i<PB_PENDING;i++)if(calls[i].used&&calls[i].id==parent){call=&calls[i];break;}if(!call)break;
  int caller=call->caller;if(caller>=0&&connections[caller].fd>=0&&connections[caller].process==process)return caller;
  parent=call->parent;
 }return -1;
}
static int put(struct pb_message *m,const void *data,size_t n){if(n>PB_DATA-m->size)return -1;memcpy(m->data+m->size,data,n);m->size+=(uint32_t)n;return 0;}
static int put32(struct pb_message *m,int32_t value){return put(m,&value,4);}
static int string16(struct pb_message *m,const char *s){
 if(!s)return put32(m,-1);size_t n=strlen(s);if(n>1024)return -1;
 if(put32(m,(int32_t)n))return -1;
 for(size_t i=0;i<=n;i++){uint16_t ch=(unsigned char)s[i];if(put(m,&ch,2))return -1;}
 while(m->size%4){unsigned char zero=0;if(put(m,&zero,1))return -1;}return 0;
}
/* Keep node IDs in queued parcels. flush_process translates them for each recipient. */
static int object(struct pb_message *m,uint32_t id){
 if(m->objects>=PB_OBJECTS)return -1;struct flat_binder_object o;memset(&o,0,sizeof(o));
 o.hdr.type=id==UINT32_MAX?BINDER_TYPE_BINDER:BINDER_TYPE_HANDLE;if(id!=UINT32_MAX)o.handle=id;
 m->offsets[m->objects++]=m->size;
 if(put(m,&o,sizeof(o)))return -1;
 return put32(m,id!=UINT32_MAX&&id<PB_NODES?(int32_t)nodes[id].stability:0);
}
static int get32(const struct pb_message *m,size_t *p,int32_t *out){if(*p>m->size||m->size-*p<4)return -1;memcpy(out,m->data+*p,4);*p+=4;return 0;}
static int getstring(const struct pb_message *m,size_t *p,char out[256]){
 int32_t n;if(get32(m,p,&n)||n<0||n>255||*p+((size_t)n+1)*2>m->size)return -1;
 for(int32_t i=0;i<n;i++){uint16_t c;memcpy(&c,m->data+*p+i*2,2);if(c<32||c>126)return -1;out[i]=(char)c;}
 out[n]=0;*p=(*p+((size_t)n+1)*2+3)&~(size_t)3;return *p<=m->size?0:-1;
}
static int token(const struct pb_message *m,size_t *p){
 const char *text="android.os.IServiceManager";size_t n=strlen(text);
 for(size_t i=0;i<=32&&i+4+(n+1)*2<=m->size;i+=4){
  int32_t length;memcpy(&length,m->data+i,4);if(length!=(int32_t)n)continue;
  size_t j;for(j=0;j<n;j++){uint16_t c;memcpy(&c,m->data+i+4+j*2,2);if(c!=(unsigned char)text[j])break;}
  if(j==n){*p=(i+4+(n+1)*2+3)&~(size_t)3;if(!parcel_header_size&&i<=sizeof(parcel_header)){parcel_header_size=i;memcpy(parcel_header,m->data,i);}return 0;}
 }
 return -1;
}
static uint32_t getobject(const struct pb_message *m,size_t *p){
 for(uint32_t i=0;i<m->objects;i++)if(m->offsets[i]>=*p&&m->offsets[i]-*p<8){
  struct flat_binder_object o;memcpy(&o,m->data+m->offsets[i],sizeof(o));*p=(size_t)m->offsets[i]+sizeof(o)+4;
  return o.hdr.type==BINDER_TYPE_HANDLE?o.handle:UINT32_MAX;
 }
 return UINT32_MAX;
}
static struct service *find_service(const char *name){for(int i=0;i<PB_SERVICES;i++)if(services[i].used&&!strcmp(services[i].name,name))return &services[i];return NULL;}
static void registration_callback(struct subscription *s,struct service *entry){
 if(!s->callback||s->callback>=PB_NODES||!nodes[s->callback].used)return;
 struct pb_message m;event_init(&m,BR_TRANSACTION);m.ptr=nodes[s->callback].ptr;m.cookie=nodes[s->callback].cookie;m.code=1;m.flags=TF_ONE_WAY;
 m.pid=(uint32_t)getpid();m.uid=(uint32_t)expected_uid;
 if(put(&m,parcel_header,parcel_header_size)||string16(&m,"android.os.IServiceCallback")||string16(&m,entry->name)||object(&m,entry->node)||attach_lease(&m,nodes[s->callback].owner))return;
 to_process(nodes[s->callback].owner,&m);
}
static int manager(int c,const struct pb_message *request,struct pb_message *reply){
 fprintf(stderr,"PRIVATE_MANAGER_TX code=%u bytes=%u objects=%u pid=%d\n",request->code,request->size,request->objects,processes[connections[c].process].pid);fflush(stderr);
 event_init(reply,BR_REPLY);reply->transaction=request->transaction;reply->pid=(uint32_t)getpid();reply->uid=(uint32_t)expected_uid;
 if(request->code==0x5f504e47u){reply->flags=TF_STATUS_CODE;return put32(reply,0);}
 if(request->code==0x5f4e5446u)return string16(reply,"android.os.IServiceManager");
 size_t at=0;if(token(request,&at))return -1;
 if(put32(reply,0))return -1;char name[256];int p=connections[c].process;
 if(request->code==1||request->code==2||request->code==3){
  if(getstring(request,&at,name))return -1;struct service *s=find_service(name);uint32_t id=s?s->node:UINT32_MAX;
  if(getenv("KEAL_VM_COMPOSER_SERVICE_EXPERIMENT"))fprintf(stderr,"PRIVATE_SERVICE_LOOKUP name=%s present=%d\n",name,s!=NULL);
  if(request->code==1)return object(reply,id);
  /* Pinned image: nullable Service union -> tag 0 -> nullable
   * ServiceWithMetadata sized parcelable { IBinder service; bool isLazyService; }. */
  if(put32(reply,1)||put32(reply,0)||put32(reply,1))return -1;
  size_t begin=reply->size;if(put32(reply,0)||object(reply,id)||put32(reply,0))return -1;
  int32_t size=(int32_t)(reply->size-begin);memcpy(reply->data+begin,&size,4);return 0;
 }
 if(request->code==4){
  if(getstring(request,&at,name)||!*name)return -1;uint32_t id=getobject(request,&at);int32_t isolated,priority;
  if(id==UINT32_MAX||!id||get32(request,&at,&isolated)||get32(request,&at,&priority))return -1;
  (void)isolated;struct service *s=find_service(name);
  if(s&&s->owner!=p)return -1;
  if(!s){for(int i=0;i<PB_SERVICES;i++)if(!services[i].used){s=&services[i];memset(s,0,sizeof(*s));s->used=1;snprintf(s->name,sizeof(s->name),"%s",name);break;}}
  if(!s)return -1;
  if(s->node!=id){hold_node(id,1);if(s->node)hold_node(s->node,0);s->node=id;}
  else hold_node(id,1);
  s->owner=p;s->priority=priority;
  fprintf(stderr,"PRIVATE_SERVICE_REGISTER name=%s owner_pid=%d node=%u stability=0x%x\n",name,processes[p].pid,id,nodes[id].stability);fflush(stderr);
  for(int i=0;i<PB_SERVICES;i++)if(subscriptions[i].used&&!strcmp(subscriptions[i].name,name))registration_callback(&subscriptions[i],s);
  return 0;
 }
 if(request->code==5){
  int32_t priority;if(get32(request,&at,&priority))return -1;int32_t count=0;
  for(int i=0;i<PB_SERVICES;i++)if(services[i].used&&(services[i].priority&priority))count++;
  if(put32(reply,count))return -1;
  for(int i=0;i<PB_SERVICES;i++)if(services[i].used&&(services[i].priority&priority)&&string16(reply,services[i].name))return -1;return 0;
 }
 if(request->code==6||request->code==7){
  if(getstring(request,&at,name))return -1;uint32_t callback=getobject(request,&at);if(callback==UINT32_MAX||!callback)return -1;
  if(request->code==6){for(int i=0;i<PB_SERVICES;i++)if(!subscriptions[i].used){subscriptions[i].used=1;subscriptions[i].process=p;subscriptions[i].callback=callback;snprintf(subscriptions[i].name,sizeof(subscriptions[i].name),"%s",name);hold_node(callback,1);struct service *s=find_service(name);if(s)registration_callback(&subscriptions[i],s);return 0;}return -1;}
  for(int i=0;i<PB_SERVICES;i++)if(subscriptions[i].used&&subscriptions[i].process==p&&subscriptions[i].callback==callback&&!strcmp(subscriptions[i].name,name)){hold_node(callback,0);subscriptions[i].used=0;return 0;}return -1;
 }
 /* This private instance declares no hardware HALs or updatable APEX service.
  * It does not borrow declarations or implementations from the host system. */
 if(request->code==8){
  if(getstring(request,&at,name)||at!=request->size)return -1;
  const char *enabled=getenv("KEAL_VM_COMPOSER_SERVICE_EXPERIMENT");struct service *live=find_service(name);
  /* Explicit private software-service discovery profile, NOT a borrowed or
   * invented host VINTF/hardware declaration. Only an ACTUALLY REGISTERED live
   * implementation is discoverable; owner death removes it in close_connection.
   * Stable version/hash are still queried from that implementation, never
   * synthesized here. Disabled default retains the old no-HAL profile. */
  int declared=enabled&&!strcmp(enabled,"1")&&!strcmp(name,"android.hardware.graphics.composer3.IComposer/default")&&live&&live->owner>=0&&live->owner<PB_CLIENTS&&processes[live->owner].used;
  /* Original guest declaration plus an actually live private stable-AIDL owner.
   * This does not claim hardware capability; original version/hash are queried
   * from the registered implementation, not synthesized in the broker. */
  if(!strcmp(name,"android.hardware.power.IPower/default")&&live&&live->owner>=0&&live->owner<PB_CLIENTS&&processes[live->owner].used&&live->node>0&&live->node<PB_NODES&&nodes[live->node].used==1&&nodes[live->node].owner==live->owner&&nodes[live->node].stability==0x3f){
   static const char manifest[]="<!--\n    Input:\n        hardware/interfaces/power/aidl/default/power-default.xml\n-->\n<manifest version=\"9.0\" type=\"device\">\n    <hal format=\"aidl\">\n        <name>android.hardware.power</name>\n        <version>5</version>\n        <fqname>IPower/default</fqname>\n    </hal>\n</manifest>\n";
   const char *root=getenv("KEAL_VM_GUEST_ROOT");char path[PATH_MAX],bytes[sizeof(manifest)];int fd=-1;
   if(root&&snprintf(path,sizeof(path),"%s/vendor/etc/vintf/manifest/power-default.xml",root)<(int)sizeof(path))fd=open(path,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
   ssize_t count=-1;if(fd>=0){do{count=read(fd,bytes,sizeof(bytes));}while(count<0&&errno==EINTR);close(fd);}
   if(count==(ssize_t)sizeof(manifest)-1&&!memcmp(bytes,manifest,sizeof(manifest)-1)){
    declared=1;fprintf(stderr,"PRIVATE_POWER_DISCOVERY original_guest_vendor_manifest=byte_verified original_VINTF_version=5 live_owner_pid=%d no_power_capability_fabrication=yes\n",processes[live->owner].pid);
   }
  }

  if(!strcmp(name,"android.hardware.health.IHealth/default")&&live&&live->owner>=0&&live->owner<PB_CLIENTS&&processes[live->owner].used&&live->node<PB_NODES&&nodes[live->node].used==1&&nodes[live->node].owner==live->owner&&nodes[live->node].stability==0x3f&&guest_health_declared()){
   declared=1;fprintf(stderr,"PRIVATE_HEALTH_DISCOVERY original_guest_vendor_manifest=byte_verified live_owner_pid=%d stable_AIDL=yes battery_data_validity=not_inferred\n",processes[live->owner].pid);
  }
  fprintf(stderr,"PRIVATE_SERVICE_DISCOVERY name=%s live=%d declared=%d source=explicit_live_private_software_registry host_VINTF=no\n",name,live!=NULL,declared);fflush(stderr);
  return put32(reply,declared);
 }
 if(request->code==9||request->code==11){if(getstring(request,&at,name))return -1;return put32(reply,0);}
 if(request->code==10){if(getstring(request,&at,name))return -1;return put32(reply,-1);}
 if(request->code==12){if(getstring(request,&at,name))return -1;return put32(reply,0);}
 if(request->code==14){
  if(getstring(request,&at,name))return -1;uint32_t id=getobject(request,&at);struct service *s=find_service(name);
  if(!s||s->owner!=p||s->node!=id)return -1;hold_node(id,0);memset(s,0,sizeof(*s));return 0;
 }
 if(request->code==15){
  if(at!=request->size)return -1;
  uint32_t count=0;for(int i=0;i<PB_SERVICES;i++)if(services[i].used)count++;
  if(put32(reply,(int32_t)count))return -1;
  for(int i=0;i<PB_SERVICES;i++)if(services[i].used){
   struct service *entry=&services[i];
   if(entry->owner<0||entry->owner>=PB_CLIENTS||!processes[entry->owner].used)return -1;
   if(put32(reply,1))return -1; /* Parcelable array element is present. */
   size_t begin=reply->size;
   if(put32(reply,0)||string16(reply,entry->name)||put32(reply,processes[entry->owner].pid))return -1;
   int32_t parcelable_size=(int32_t)(reply->size-begin);memcpy(reply->data+begin,&parcelable_size,sizeof(parcelable_size));
  }
  fprintf(stderr,"PRIVATE_SERVICE_DEBUG_INFO count=%u source=live_private_registry real_pids=yes\n",count);fflush(stderr);return 0;
 }
 fprintf(stderr,"PRIVATE_BINDER_UNSUPPORTED servicemanager_code=%u\n",request->code);fflush(stderr);return -1;
}
static void close_connection(int c){
 int p=connections[c].process;
 if(p>=0&&p<PB_CLIENTS&&connections[c].registered&&processes[p].spawn_registered>0)processes[p].spawn_registered--;
 if(p>=0&&p<PB_CLIENTS&&processes[p].control==connections[c].fd)processes[p].control=-1;
 close(connections[c].fd);connections[c].fd=-1;discard(&connections[c].first,&connections[c].last);
 for(int i=0;i<PB_PENDING;i++)if(calls[i].used&&calls[i].caller==c)calls[i].caller=-1;
 if(p<0||p>=PB_CLIENTS)return;int alive=0;
 for(int i=0;i<PB_CLIENTS;i++)if(connections[i].fd>=0&&connections[i].hello&&connections[i].process==p)alive++;
 if(alive)return;
 if(trace_refs)fprintf(stderr,"PB_PROCESS_GONE pid=%d\n",processes[p].pid);
 // Complete real outstanding calls with DEAD_REPLY when the actual owner dies.
 for(int i=0;i<PB_PENDING;i++)if(calls[i].used&&calls[i].callee==p){int caller=calls[i].caller;calls[i].used=0;if(caller>=0){if(connections[caller].sync)connections[caller].sync--;simple(caller,BR_DEAD_REPLY);}}
 retire_process_leases(p);
 // Release this process's real strong/weak references to surviving owners.
 for(uint32_t h=1;h<PB_HANDLES;h++)while(processes[p].refs[h]){processes[p].refs[h]--;hold_node(processes[p].handles[h],0);}
 for(uint32_t h=1;h<PB_HANDLES;h++)while(processes[p].weak_refs[h]){processes[p].weak_refs[h]--;hold_weak_node(processes[p].handles[h],0);}
 for(int i=0;i<PB_HANDLES;i++)if(deaths[i].used&&deaths[i].process==p)deaths[i].used=0;
 for(int i=0;i<PB_SERVICES;i++)if(services[i].used&&services[i].owner==p){hold_node(services[i].node,0);memset(&services[i],0,sizeof(services[i]));}
 for(int i=0;i<PB_SERVICES;i++)if(subscriptions[i].used&&subscriptions[i].process==p){hold_node(subscriptions[i].callback,0);subscriptions[i].used=0;}
 for(uint32_t id=1;id<PB_NODES;id++)if(nodes[id].used==1&&nodes[id].owner==p){
  nodes[id].used=2; /* DEAD before releasing other owners' last refs. */
  for(int i=0;i<PB_HANDLES;i++)if(deaths[i].used&&deaths[i].node==id){struct pb_message m;event_init(&m,BR_DEAD_BINDER);m.cookie=deaths[i].cookie;to_process(deaths[i].process,&m);deaths[i].used=0;}
  reap_node(id);
 }
 discard(&processes[p].first,&processes[p].last);
 for(uint32_t id=1;id<PB_NODES;id++)if(nodes[id].used==2)reap_node(id);
 memset(&processes[p],0,sizeof(processes[p]));
}
static int process_for(int pid,int uid){
 for(int i=0;i<PB_CLIENTS;i++)if(processes[i].used&&processes[i].pid==pid)return i;
 for(int i=0;i<PB_CLIENTS;i++)if(!processes[i].used){memset(&processes[i],0,sizeof(processes[i]));processes[i].used=1;processes[i].pid=pid;processes[i].uid=uid;processes[i].control=-1;processes[i].max_threads=16;return i;}
 return -1;
}
static void handle(int c,struct pb_message *m){
 struct connection *con=&connections[c];struct pb_message ack;pb_init(&ack,PB_ACK);
 if(m->fd_count&&(!con->hello||(m->op!=PB_TX&&m->op!=PB_REPLY))){
  ack.status=EPROTO;
  pb_send(con->fd,&ack);
  shutdown(con->fd,SHUT_RDWR);
  return;
 }
 if(!con->hello){
  struct ucred peer;socklen_t length=sizeof(peer);
  if(m->op!=PB_HELLO||m->size!=PB_TOKEN||memcmp(m->data,expected_token,PB_TOKEN)||getsockopt(con->fd,SOL_SOCKET,SO_PEERCRED,&peer,&length)||peer.uid!=(uid_t)expected_uid){ack.status=EACCES;pb_send(con->fd,&ack);shutdown(con->fd,SHUT_RDWR);return;}
  int p=process_for(peer.pid,peer.uid);if(p<0){ack.status=ENOSPC;pb_send(con->fd,&ack);return;}
  con->hello=1;con->process=p;if(m->kind==PB_CONTROL)processes[p].control=con->fd;
  ack.target=(uint64_t)p;ack.pid=(uint32_t)peer.pid;ack.uid=(uint32_t)peer.uid;ack.kind=BINDER_CURRENT_PROTOCOL_VERSION;pb_send(con->fd,&ack);return;
 }
 int p=con->process;
 if(m->buffer_token&&m->op!=PB_FREE_BUFFER){ack.status=EPROTO;pb_send(con->fd,&ack);return;}
 if(gp_service_message(m,&ack)){pb_send(con->fd,&ack);if(gp_service_fatal())_exit(5);return;}
 if(m->op==PB_READ){
  if(m->flags&~PB_READ_NONBLOCK){ack.status=EINVAL;pb_send(con->fd,&ack);return;}
  con->waiting=1;processes[p].notified=0;flush_process(p);
  /* A polling driver read must not strand a Health/Looper event thread in
   * recv after its currently available commands have been consumed. */
  if(con->waiting&&(m->flags&PB_READ_NONBLOCK)){con->waiting=0;ack.status=EAGAIN;pb_send(con->fd,&ack);}
  return;
 }
 if(m->op==PB_LOOPER){
  if(m->code==BC_EXIT_LOOPER){if(!con->looper)ack.status=EINVAL;else {con->looper=0;if(con->registered&&processes[p].spawn_registered>0)processes[p].spawn_registered--;con->registered=0;}}
  else if(m->code==BC_ENTER_LOOPER){if(con->looper)ack.status=EINVAL;else con->looper=1;}
  else if(m->code==BC_REGISTER_LOOPER){if(con->looper||!processes[p].spawn_requested)ack.status=EINVAL;else {con->looper=1;con->registered=1;processes[p].spawn_requested=0;processes[p].spawn_registered++;fprintf(stderr,"PRIVATE_LOOPER_REGISTERED peer_pid=%d actual_registered=%d max=%d\n",processes[p].pid,processes[p].spawn_registered,processes[p].max_threads);}}
  else ack.status=EINVAL;
 }else if(m->op==PB_FREE_BUFFER){ack.status=retire_lease(m->buffer_token,p);
 }else if(m->op==PB_CONFIG){if(m->target>64)ack.status=EINVAL;else processes[p].max_threads=(int)m->target;
 }else if(m->op==PB_QUERY){uint32_t id=node_for_handle(p,(uint32_t)m->target);if(id==UINT32_MAX||(id&&nodes[id].used!=1))ack.status=ENOENT;else ack.target=id?nodes[id].holds:1;
 }else if(m->op==PB_REF&&(m->code==BC_ACQUIRE_DONE||m->code==BC_INCREFS_DONE)){ack.status=acknowledge_node(p,m);
 }else if(m->op==PB_REF){
  uint32_t h=(uint32_t)m->target,id=node_for_handle(p,h);
  if(trace_refs)fprintf(stderr,"PB_REF_COMMAND pid=%d cmd=%x node=%u handle=%u\n",processes[p].pid,m->code,id,h);
  // Ref/death acknowledgements are legal after the referenced owner has died.
  if(h>=PB_HANDLES||id==UINT32_MAX)ack.status=ENOENT;
  else if(m->code==BC_ACQUIRE){processes[p].refs[h]++;hold_node(id,1);}
  else if(m->code==BC_INCREFS){processes[p].weak_refs[h]++;hold_weak_node(id,1);}
  else if(m->code==BC_DECREFS){if(processes[p].weak_refs[h]){processes[p].weak_refs[h]--;hold_weak_node(id,0);}}
  else if(m->code==BC_RELEASE){if(processes[p].refs[h]){processes[p].refs[h]--;hold_node(id,0);}}
  else if(m->code==BC_REQUEST_DEATH_NOTIFICATION){int slot=-1;for(int i=0;i<PB_HANDLES;i++)if(!deaths[i].used){slot=i;break;}if(slot<0)ack.status=ENOSPC;else deaths[slot]=(struct death){1,p,id,m->cookie};}
  else if(m->code==BC_CLEAR_DEATH_NOTIFICATION){for(int i=0;i<PB_HANDLES;i++)if(deaths[i].used&&deaths[i].process==p&&deaths[i].cookie==m->cookie)deaths[i].used=0;struct pb_message e;event_init(&e,BR_CLEAR_DEATH_NOTIFICATION_DONE);e.cookie=m->cookie;to_thread(c,&e);reap_node(id);}
  else if(m->code!=BC_INCREFS&&m->code!=BC_DECREFS&&m->code!=BC_ACQUIRE_DONE&&m->code!=BC_INCREFS_DONE&&m->code!=BC_DEAD_BINDER_DONE)ack.status=ENOTSUP;
 }else if(m->op==PB_TX){
  uint32_t id=node_for_handle(p,(uint32_t)m->target);m->transaction=next_call++;
  if(id==UINT32_MAX||id>=PB_NODES||objects_in(c,m)){simple(c,BR_FAILED_REPLY);}
  else if(id&&(nodes[id].used!=1||m->target>=PB_HANDLES||!processes[p].refs[m->target])){simple(c,BR_DEAD_REPLY);}
  else if(m->fd_count&&(!id||!(nodes[id].flags&FLAT_BINDER_FLAG_ACCEPTS_FDS))){simple(c,BR_FAILED_REPLY);}
  else if(!id){struct pb_message reply;int failed=manager(c,m,&reply);if(!failed)failed=attach_lease(&reply,p);simple(c,BR_TRANSACTION_COMPLETE);if(failed)simple(c,BR_FAILED_REPLY);else to_thread(c,&reply);}
  else {
   int slot=-1;
   if(!(m->flags&TF_ONE_WAY)){for(int i=0;i<PB_PENDING;i++)if(!calls[i].used){slot=i;break;}}
   if(!(m->flags&TF_ONE_WAY)&&slot<0)simple(c,BR_FAILED_REPLY);
   else {
    uint64_t parent=incoming_call(c);int nested=(m->flags&TF_ONE_WAY)?-1:nested_recipient(parent,nodes[id].owner);
    if(slot>=0){calls[slot]=(struct call){.used=1,.caller=c,.callee=nodes[id].owner,.callee_connection=-1,.id=m->transaction,.parent=parent,.flags=m->flags};con->sync++;}
    m->op=PB_EVENT;m->event=BR_TRANSACTION;m->ptr=nodes[id].ptr;m->cookie=nodes[id].cookie;m->pid=(uint32_t)processes[p].pid;m->uid=(uint32_t)processes[p].uid;
    if(attach_lease(m,nodes[id].owner)||(nested>=0?to_thread(nested,m):to_process(nodes[id].owner,m))){if(slot>=0){calls[slot].used=0;con->sync--;}simple(c,BR_FAILED_REPLY);}else simple(c,BR_TRANSACTION_COMPLETE);
   }
  }
 }else if(m->op==PB_REPLY){
  int slot=-1;for(int i=0;i<PB_PENDING;i++)if(calls[i].used&&calls[i].id==m->transaction){slot=i;break;}
  if(slot<0)ack.status=EINVAL;
  else if(calls[slot].callee!=p)ack.status=EACCES;
  else {
   int caller=calls[slot].caller;
   uint32_t flags=calls[slot].flags;
   calls[slot].used=0;
   if(caller>=0){
    if(connections[caller].sync)connections[caller].sync--;
    if((m->fd_count&&!(flags&TF_ACCEPT_FDS))||objects_in(c,m))simple(caller,BR_FAILED_REPLY);
    else {m->op=PB_EVENT;m->event=BR_REPLY;m->pid=(uint32_t)processes[p].pid;m->uid=(uint32_t)processes[p].uid;if(attach_lease(m,connections[caller].process))simple(caller,BR_FAILED_REPLY);else to_thread(caller,m);}
   }
   simple(c,BR_TRANSACTION_COMPLETE);
  }
 }else ack.status=ENOTSUP;
 if(ack.status||m->op==PB_TX||m->op==PB_REPLY)for(uint32_t id=1;id<PB_NODES;id++)if(nodes[id].used==1&&nodes[id].owner==p&&!nodes[id].holds&&!nodes[id].weak_holds)reap_node(id);
 if(ack.status)fprintf(stderr,"PRIVATE_BROKER_REQUEST_ERROR peer_pid=%d op=%u code=%u status=%d connection=%d waiting=%d sync=%d\n",processes[p].pid,m->op,m->code,ack.status,c,con->waiting,con->sync);
 pb_send(con->fd,&ack);flush_process(p);
}
static int kernel_uid(void){FILE *f=fopen("/proc/self/status","r");char line[256];unsigned real,effective;if(f){while(fgets(line,sizeof(line),f))if(sscanf(line,"Uid: %u %u",&real,&effective)==2){fclose(f);return (int)effective;}fclose(f);}return (int)getuid();}
int main(void){
 const char *name=getenv("KEAL_VM_BINDER_SOCKET"),*token_value=getenv("KEAL_VM_BINDER_TOKEN");
 if(!name||!token_value||strlen(token_value)!=PB_TOKEN)return 2;memcpy(expected_token,token_value,PB_TOKEN);expected_uid=kernel_uid();
 trace_refs=getenv("KEAL_VM_BINDER_TRACE")!=NULL;
 for(int i=0;i<PB_CLIENTS;i++){connections[i].fd=-1;connections[i].process=-1;}
 int fd=socket(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0);struct sockaddr_un address;socklen_t length;
 if(fd<0||pb_address(name,&address,&length)||bind(fd,(struct sockaddr*)&address,length)||listen(fd,32)){perror("PRIVATE_BINDER_LISTEN_FAILED");return 3;}
 if(gp_service_start(getenv("KEAL_VM_GUEST_ROOT"),getenv("KEAL_VM_PROPERTY_FILE"))){int saved=errno;fprintf(stderr,"GUEST_PROPERTY_SERVICE_START_FAILED errno=%d\n",saved);errno=saved;perror("GUEST_PROPERTY_SERVICE_START_FAILED");return 5;}
 signal(SIGPIPE,SIG_IGN);fprintf(stderr,"PRIVATE_BINDER_BROKER_READY protocol=%u uid=%d private_service_manager=yes host_binder=no\n",PB_VERSION,expected_uid);fflush(stderr);
 for(;;){
  struct pollfd fds[PB_CLIENTS+1];fds[0]=(struct pollfd){fd,POLLIN,0};for(int i=0;i<PB_CLIENTS;i++)fds[i+1]=(struct pollfd){connections[i].fd,POLLIN,0};
  int n=poll(fds,PB_CLIENTS+1,-1);if(n<0){if(errno==EINTR)continue;return 4;}
  if(fds[0].revents&POLLIN){int client=accept4(fd,NULL,NULL,SOCK_CLOEXEC);int slot=-1;for(int i=0;i<PB_CLIENTS;i++)if(connections[i].fd<0){slot=i;break;}if(slot<0)close(client);else{memset(&connections[slot],0,sizeof(connections[slot]));connections[slot].fd=client;connections[slot].process=-1;}}
  for(int i=0;i<PB_CLIENTS;i++)if(connections[i].fd>=0&&fds[i+1].revents){
   if(fds[i+1].revents&(POLLERR|POLLHUP|POLLNVAL)){if(trace_refs)fprintf(stderr,"PRIVATE_CONNECTION_CLOSE reason=poll connection=%d fd=%d peer_pid=%d revents=0x%x\n",i,connections[i].fd,connections[i].process>=0?processes[connections[i].process].pid:-1,fds[i+1].revents);close_connection(i);continue;}
   if(fds[i+1].revents&POLLIN){struct pb_message *m=malloc(sizeof(*m));if(!m||pb_recv(connections[i].fd,m,0)){fprintf(stderr,"PRIVATE_CONNECTION_CLOSE reason=receive connection=%d fd=%d peer_pid=%d errno=%d\n",i,connections[i].fd,connections[i].process>=0?processes[connections[i].process].pid:-1,errno);free(m);close_connection(i);continue;}handle(i,m);pb_close_owned(m);free(m);}
  }
 }
}
