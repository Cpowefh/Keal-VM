/* Original user-space Binder ABI adapter. Real private Unix IPC, never host Binder.
 * Limited, explicitly checked subset: ordinary transactions and binder objects.
 * Flat FD objects travel by SCM_RIGHTS. Scatter/gather is unsupported.
 */
#define _GNU_SOURCE 1
#include "private_binder.h"
#include "guest_ashmem_compat.h"
#include <linux/android/binder.h>
#include <linux/ashmem.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <stdio.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/eventfd.h>
#include <poll.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
extern const char *guest_boot_environment(const char *name);
static _Atomic int private_fd=-1;
static pthread_mutex_t connection_lock=PTHREAD_MUTEX_INITIALIZER;
struct private_socket_identity {dev_t device;ino_t inode;pid_t broker_pid;};
static struct private_socket_identity control_identity;
struct buffer {struct buffer *next;uint64_t size,buffer_token;unsigned char bytes[];};
static struct buffer *buffers;
static pthread_mutex_t buffer_lock=PTHREAD_MUTEX_INITIALIZER;
struct thread_state {struct private_socket_identity identity;int fd,has_pending;unsigned depth;uint64_t stack[64];struct pb_message pending;};
static int return_buffer_lease(struct thread_state *thread,uint64_t token);
static pthread_key_t thread_key;static pthread_once_t thread_once=PTHREAD_ONCE_INIT;
static void initialize_thread(void);
static int raw_close(int fd){return (int)syscall(SYS_close,fd);}
static int unsupported(const char *kind,uint32_t value){fprintf(stderr,"PRIVATE_BINDER_UNSUPPORTED %s=0x%x\n",kind,value);fflush(stderr);errno=ENOTSUP;return -1;}
static int connect_broker(unsigned kind){
 const char *name=guest_boot_environment("KEAL_VM_BINDER_SOCKET"),*token=guest_boot_environment("KEAL_VM_BINDER_TOKEN");
 if(!name||!token||strlen(token)!=PB_TOKEN){errno=ENOTCONN;return -1;}
 struct sockaddr_un address;socklen_t length;
 if(pb_address(name,&address,&length))return -1;
 int fd=socket(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0);if(fd<0)return -1;
 if(connect(fd,(struct sockaddr*)&address,length)){raw_close(fd);return -1;}
 struct pb_message *m=calloc(1,sizeof(*m));if(!m){raw_close(fd);return -1;}
 pb_init(m,PB_HELLO);m->kind=kind;m->size=PB_TOKEN;memcpy(m->data,token,PB_TOKEN);
 int saved=0;
 if(pb_send(fd,m)||pb_recv(fd,m,0))saved=errno;
 else if(m->op!=PB_ACK||m->fd_count)saved=EPROTO;
 else if(m->status)saved=m->status;
 else if(m->kind!=BINDER_CURRENT_PROTOCOL_VERSION)saved=EPROTO;
 pb_close_owned(m);
 if(saved){free(m);raw_close(fd);errno=saved;return -1;}
 free(m);return fd;
}
/* Observation only: never opens a new connection, repairs a stale fd,
 * consumes a message, returns fake readiness, or touches host Binder. */
static int socket_identity(int fd,struct private_socket_identity *identity){
 struct stat st;struct ucred peer;socklen_t size=sizeof(peer);
 if(syscall(SYS_fcntl,fd,F_GETFD)<0||fstat(fd,&st))return errno;
 if(!S_ISSOCK(st.st_mode))return ENOTSOCK;
 if(getsockopt(fd,SOL_SOCKET,SO_PEERCRED,&peer,&size))return errno;
 if(size!=sizeof(peer)||peer.uid!=getuid()||peer.pid<=0)return EACCES;
 *identity=(struct private_socket_identity){st.st_dev,st.st_ino,peer.pid};return 0;
}
static int socket_status(int fd,const struct private_socket_identity *expected){
 struct private_socket_identity actual;int error=socket_identity(fd,&actual);if(error)return error;
 if(actual.device!=expected->device||actual.inode!=expected->inode||actual.broker_pid!=expected->broker_pid)return ESTALE;
 struct pollfd ready={.fd=fd,.events=POLLIN};int n;do{n=poll(&ready,1,0);}while(n<0&&errno==EINTR);
 if(n<0)return errno;
 if(ready.revents&POLLNVAL)return EBADF;
 if(ready.revents&(POLLERR|POLLHUP))return ENOTCONN;
 return 0;
}
int private_binder_transport_status(void){
 pthread_mutex_lock(&connection_lock);
 int fd=atomic_load(&private_fd),error=fd<0?ENOTCONN:socket_status(fd,&control_identity);
 pthread_mutex_unlock(&connection_lock);
 if(error)return error;
 pthread_once(&thread_once,initialize_thread);
 struct thread_state *current=pthread_getspecific(thread_key);
 return current?socket_status(current->fd,&current->identity):0;
}
int private_binder_probe(void){if(atomic_load(&private_fd)>=0)return 0;int fd=connect_broker(PB_CONTROL);if(fd<0)return -1;raw_close(fd);return 0;}
int private_binder_open(const char *path,int flags){
 (void)flags;
 if(!path||strcmp(path,"/dev/binder"))return -2;
 if(!guest_boot_environment("KEAL_VM_BINDER_SOCKET"))return -2;
 pthread_mutex_lock(&connection_lock);
 if(atomic_load(&private_fd)>=0){pthread_mutex_unlock(&connection_lock);errno=EBUSY;return -1;}
 int fd=connect_broker(PB_CONTROL);if(fd>=0){int error=socket_identity(fd,&control_identity);if(error){raw_close(fd);fd=-1;errno=error;}}
 if(fd>=0){atomic_store(&private_fd,fd);fprintf(stderr,"PRIVATE_BINDER_DRIVER_CONNECTED fd=%d pid=%d uid=%d transport=private-seqpacket host_binder=no\n",fd,getpid(),getuid());fflush(stderr);}
 pthread_mutex_unlock(&connection_lock);return fd;
}

/* HIDL has no available service domain in this runtime. Give libhidlbase a
 * small, separate local Binder-ABI endpoint that initializes successfully but
 * reports every synchronous remote transaction as dead. It never connects to
 * /dev/hwbinder, /dev/vndbinder, the HIDL broker, or ordinary private Binder;
 * it registers and serves no HIDL object. This prevents the framework's
 * ProcessState constructor from aborting just because the kernel driver is
 * unavailable, while preserving truthful no-service behavior. */
#define HIDL_FD_SLOTS 16
#define HIDL_EVENT_CAPACITY 256
#define HIDL_MAX_LOOPERS 65
#define HIDL_MAX_THREADS 128
struct hidl_fd_state;
/* Replies belong to the issuing pthread, never to the fd-wide looper pool.
 * TLS ownership, rather than a numeric TID, also prevents TID-reuse aliasing. */
struct hidl_thread {
 struct hidl_thread *next_slot,*next_tls;
 struct hidl_fd_state *slot;
 uint64_t generation;
 unsigned looper,head,count;
 uint32_t events[HIDL_EVENT_CAPACITY];
};
struct hidl_fd_state {
 int fd;uint64_t generation;unsigned domain,max_threads,loopers,count,thread_count;
 struct hidl_thread *threads;
};
static struct hidl_fd_state hidl_fds[HIDL_FD_SLOTS];
static pthread_mutex_t hidl_lock=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t hidl_ready=PTHREAD_COND_INITIALIZER;
static pthread_once_t hidl_once=PTHREAD_ONCE_INIT;
static pthread_key_t hidl_thread_key;
static int hidl_key_error;
static unsigned hidl_logged_transactions;
static uint64_t hidl_generation;
/* eventfd readiness is an fd-wide hint. BINDER_WRITE_READ consumes only the
 * calling thread's events; a different polling thread cannot steal replies. */
static int hidl_sync_eventfd(struct hidl_fd_state *slot){
 uint64_t value;ssize_t n;
 for(;;){
  n=(ssize_t)syscall(SYS_read,slot->fd,&value,sizeof(value));
  if(n==(ssize_t)sizeof(value))continue;
  if(n<0&&errno==EINTR)continue;
  if(n<0&&errno==EAGAIN)break;
  if(n>=0)errno=EIO;
  return -1;
 }
 if(!slot->count)return 0;
 value=1;
 do{n=(ssize_t)syscall(SYS_write,slot->fd,&value,sizeof(value));}while(n<0&&errno==EINTR);
 if(n==(ssize_t)sizeof(value)||(n<0&&errno==EAGAIN))return 0;
 if(n>=0)errno=EIO;
 return -1;
}
static void hidl_detach_thread(struct hidl_thread *t){
 struct hidl_fd_state *slot=t->slot;
 if(slot&&slot->generation==t->generation){
  struct hidl_thread **at=&slot->threads;
  while(*at&&*at!=t)at=&(*at)->next_slot;
  if(*at){*at=t->next_slot;slot->thread_count--;slot->count-=t->count;slot->loopers-=t->looper;}
 }
 t->slot=NULL;t->next_slot=NULL;t->looper=t->head=t->count=0;
}
static void hidl_destroy_threads(void *value){
 pthread_mutex_lock(&hidl_lock);
 struct hidl_thread *t=value;
 while(t){
  struct hidl_thread *next=t->next_tls;struct hidl_fd_state *slot=t->slot;
  hidl_detach_thread(t);
  if(slot&&slot->fd>=0)(void)hidl_sync_eventfd(slot);
  free(t);t=next;
 }
 pthread_cond_broadcast(&hidl_ready);pthread_mutex_unlock(&hidl_lock);
}
static void hidl_initialize(void){
 for(unsigned i=0;i<HIDL_FD_SLOTS;i++)hidl_fds[i].fd=-1;
 hidl_key_error=pthread_key_create(&hidl_thread_key,hidl_destroy_threads);
}
static struct hidl_fd_state *hidl_find_locked(int fd){
 if(fd<0)return NULL;
 pthread_once(&hidl_once,hidl_initialize);
 for(unsigned i=0;i<HIDL_FD_SLOTS;i++)if(hidl_fds[i].fd==fd)return &hidl_fds[i];
 return NULL;
}
static struct hidl_thread *hidl_current_thread(struct hidl_fd_state *slot){
 if(hidl_key_error){errno=hidl_key_error;return NULL;}
 struct hidl_thread *head=pthread_getspecific(hidl_thread_key),*reusable=NULL;
 for(struct hidl_thread *t=head;t;t=t->next_tls){
  if(t->slot==slot&&t->generation==slot->generation)return t;
  if(!t->slot)reusable=t;
 }
 if(slot->thread_count>=HIDL_MAX_THREADS){errno=EUSERS;return NULL;}
 struct hidl_thread *t=reusable;
 if(!t){
  t=calloc(1,sizeof(*t));if(!t)return NULL;t->next_tls=head;
  int error=pthread_setspecific(hidl_thread_key,t);
  if(error){free(t);errno=error;return NULL;}
 }
 t->slot=slot;t->generation=slot->generation;t->next_slot=slot->threads;
 slot->threads=t;slot->thread_count++;return t;
}
int private_hidl_open(const char *path,int flags){
 unsigned domain=!path?0u:!strcmp(path,"/dev/hwbinder")?1u:!strcmp(path,"/dev/vndbinder")?2u:0u;
 if(!domain)return -2;
 if(!guest_boot_environment("KEAL_VM_BINDER_SOCKET"))return -2;
 if((flags&O_ACCMODE)!=O_RDWR){errno=EACCES;return -1;}
 pthread_once(&hidl_once,hidl_initialize);
 if(hidl_key_error){errno=hidl_key_error;return -1;}
 int fd=eventfd(0,EFD_CLOEXEC|EFD_NONBLOCK);if(fd<0)return -1;
 pthread_mutex_lock(&hidl_lock);struct hidl_fd_state *slot=NULL;
 for(unsigned i=0;i<HIDL_FD_SLOTS;i++)if(hidl_fds[i].fd<0){slot=&hidl_fds[i];break;}
 if(!slot){pthread_mutex_unlock(&hidl_lock);raw_close(fd);errno=EMFILE;return -1;}
 memset(slot,0,sizeof(*slot));slot->fd=fd;slot->generation=++hidl_generation;slot->domain=domain;pthread_mutex_unlock(&hidl_lock);
 fprintf(stderr,"GUEST_HIDL_NO_SERVICE_FD domain=%s fd=%d backend=local-eventfd host_binder=no services=none reply=dead-object\n",domain==1?"hwbinder":"vndbinder",fd);fflush(stderr);
 return fd;
}
int private_hidl_close(int fd){
 int found=0;pthread_mutex_lock(&hidl_lock);struct hidl_fd_state *slot=hidl_find_locked(fd);
 if(slot){
  while(slot->threads)hidl_detach_thread(slot->threads);
  slot->fd=-1;slot->generation=++hidl_generation;slot->domain=slot->max_threads=0;
  found=1;pthread_cond_broadcast(&hidl_ready);
 }
 pthread_mutex_unlock(&hidl_lock);return found;
}
int private_hidl_is_fd(int fd){if(fd<0)return 0;pthread_mutex_lock(&hidl_lock);int found=hidl_find_locked(fd)!=NULL;pthread_mutex_unlock(&hidl_lock);return found;}
static void hidl_enqueue(struct hidl_thread *t,uint32_t event){
 unsigned index=(t->head+t->count)%HIDL_EVENT_CAPACITY;t->events[index]=event;t->count++;t->slot->count++;
}
static int hidl_add_looper(struct hidl_thread *t){
 struct hidl_fd_state *slot=t->slot;
 if(t->looper){errno=EALREADY;return -1;}
 if(slot->loopers>=slot->max_threads+1||slot->loopers>=HIDL_MAX_LOOPERS){errno=EUSERS;return -1;}
 t->looper=1;slot->loopers++;return 0;
}
static int hidl_write_commands(struct hidl_fd_state *slot,struct hidl_thread *t,struct binder_write_read *b){
 const unsigned char *p=(const unsigned char *)(uintptr_t)b->write_buffer;size_t at=(size_t)b->write_consumed;
 while(at<(size_t)b->write_size){
  if((size_t)b->write_size-at<sizeof(uint32_t)){errno=EINVAL;return -1;}
  uint32_t command;memcpy(&command,p+at,sizeof(command));size_t payload=_IOC_SIZE(command);
  if(payload>(size_t)b->write_size-at-sizeof(command)){errno=EINVAL;return -1;}
  const unsigned char *arg=p+at+sizeof(command);
  if(command==BC_TRANSACTION){
   if(payload!=sizeof(struct binder_transaction_data)){errno=EINVAL;return -1;}
   struct binder_transaction_data transaction;memcpy(&transaction,arg,sizeof(transaction));
   unsigned needed=1u+((transaction.flags&TF_ONE_WAY)?0u:1u);
   if(needed>HIDL_EVENT_CAPACITY-t->count){errno=ENOBUFS;return -1;}
   hidl_enqueue(t,BR_TRANSACTION_COMPLETE);
   if(!(transaction.flags&TF_ONE_WAY)){
    hidl_enqueue(t,BR_DEAD_REPLY);
    if(hidl_logged_transactions<16){fprintf(stderr,"GUEST_HIDL_NO_SERVICE_TRANSACTION domain=%s handle=%u code=%u result=BR_DEAD_REPLY host_binder=no\n",slot->domain==1?"hwbinder":"vndbinder",transaction.target.handle,transaction.code);fflush(stderr);hidl_logged_transactions++;}
   }
  }else if(command==BC_ACQUIRE||command==BC_RELEASE||command==BC_INCREFS||command==BC_DECREFS){
   if(payload!=sizeof(uint32_t)){errno=EINVAL;return -1;}
   uint32_t handle;memcpy(&handle,arg,sizeof(handle));
   if(handle!=0){errno=ENOENT;return -1;}
  }else if(command==BC_ENTER_LOOPER||command==BC_REGISTER_LOOPER){
   if(payload){errno=EINVAL;return -1;}
   if(hidl_add_looper(t))return -1;
  }else if(command==BC_EXIT_LOOPER){
   if(payload){errno=EINVAL;return -1;}
   if(!t->looper){errno=EPROTO;return -1;}
   t->looper=0;slot->loopers--;
  }else{
   fprintf(stderr,"GUEST_HIDL_UNSUPPORTED_WRITE_COMMAND domain=%s command=0x%x result=ENOTSUP\n",slot->domain==1?"hwbinder":"vndbinder",command);fflush(stderr);errno=ENOTSUP;return -1;
  }
  at+=sizeof(command)+payload;b->write_consumed=at;
 }
 return 0;
}
static void hidl_cancel_unlock(void *unused){(void)unused;pthread_mutex_unlock(&hidl_lock);}
static int hidl_wait_locked(void){
 int result;
 /* cond_wait reacquires the lock before cancellation cleanup; unlock it before
  * the TLS destructor runs, otherwise cancellation deadlocks the whole domain. */
 pthread_cleanup_push(hidl_cancel_unlock,NULL);
 result=pthread_cond_wait(&hidl_ready,&hidl_lock);
 pthread_cleanup_pop(0);
 return result;
}
int private_hidl_ioctl(int fd,unsigned long request,uintptr_t argument,int *handled){
 if(!handled){errno=EFAULT;return -1;}*handled=0;
 pthread_mutex_lock(&hidl_lock);struct hidl_fd_state *slot=hidl_find_locked(fd);
 if(!slot){pthread_mutex_unlock(&hidl_lock);return 0;}*handled=1;uint64_t generation=slot->generation;
 if(request==BINDER_VERSION){struct binder_version version;if(!argument){pthread_mutex_unlock(&hidl_lock);errno=EFAULT;return -1;}version.protocol_version=BINDER_CURRENT_PROTOCOL_VERSION;memcpy((void *)argument,&version,sizeof(version));pthread_mutex_unlock(&hidl_lock);return 0;}
 if(request==BINDER_SET_MAX_THREADS){uint32_t maximum;if(!argument){pthread_mutex_unlock(&hidl_lock);errno=EFAULT;return -1;}memcpy(&maximum,(void *)argument,sizeof(maximum));if(maximum>64){pthread_mutex_unlock(&hidl_lock);errno=EINVAL;return -1;}slot->max_threads=maximum;pthread_mutex_unlock(&hidl_lock);return 0;}
 if(request==BINDER_THREAD_EXIT){
  struct hidl_thread *head=hidl_key_error?NULL:pthread_getspecific(hidl_thread_key);
  for(struct hidl_thread *t=head;t;t=t->next_tls)if(t->slot==slot&&t->generation==generation){hidl_detach_thread(t);break;}
  int result=hidl_sync_eventfd(slot),saved=errno;pthread_mutex_unlock(&hidl_lock);if(result)errno=saved;return result;
 }
 if(request==BINDER_WRITE_READ){
  struct binder_write_read *b=(struct binder_write_read *)argument;
  if(!b||(b->write_size&&!b->write_buffer)||(b->read_size&&!b->read_buffer)||b->write_size>1024*1024||b->read_size>1024*1024){pthread_mutex_unlock(&hidl_lock);errno=EFAULT;return -1;}
  if(b->write_consumed>b->write_size||b->read_consumed>b->read_size){pthread_mutex_unlock(&hidl_lock);errno=EINVAL;return -1;}
  struct hidl_thread *t=hidl_current_thread(slot);if(!t){int saved=errno;pthread_mutex_unlock(&hidl_lock);errno=saved;return -1;}
  if(hidl_write_commands(slot,t,b)){int saved=errno;(void)hidl_sync_eventfd(slot);if(slot->count)pthread_cond_broadcast(&hidl_ready);pthread_mutex_unlock(&hidl_lock);errno=saved;return -1;}
  if(hidl_sync_eventfd(slot)){int saved=errno;pthread_mutex_unlock(&hidl_lock);errno=saved;return -1;}
  if(slot->count)pthread_cond_broadcast(&hidl_ready);
  unsigned char *output=(unsigned char *)(uintptr_t)b->read_buffer;
  while(b->read_consumed<b->read_size&&t->count==0&&slot->fd==fd&&slot->generation==generation){
   int wait_result=hidl_wait_locked();
   if(wait_result){pthread_mutex_unlock(&hidl_lock);errno=wait_result;return -1;}
  }
  if(slot->fd!=fd||slot->generation!=generation){pthread_mutex_unlock(&hidl_lock);errno=EBADF;return -1;}
  if(b->read_consumed<b->read_size&&t->count&&b->read_size-b->read_consumed<sizeof(uint32_t)){pthread_mutex_unlock(&hidl_lock);errno=ENOSPC;return -1;}
  while(t->count&&b->read_size-b->read_consumed>=sizeof(uint32_t)){
   uint32_t event=t->events[t->head];memcpy(output+b->read_consumed,&event,sizeof(event));b->read_consumed+=sizeof(event);
   t->head=(t->head+1)%HIDL_EVENT_CAPACITY;t->count--;slot->count--;
  }
  int result=hidl_sync_eventfd(slot),saved=errno;pthread_mutex_unlock(&hidl_lock);if(result)errno=saved;return result;
 }
 pthread_mutex_unlock(&hidl_lock);
 fprintf(stderr,"GUEST_HIDL_UNSUPPORTED_IOCTL request=0x%lx result=ENOTSUP host_binder=no\n",request);fflush(stderr);errno=ENOTSUP;return -1;
}
static void destroy_thread(void *value){struct thread_state *t=value;if(t){
 if(t->has_pending){if(return_buffer_lease(t,t->pending.buffer_token))fprintf(stderr,"PRIVATE_BINDER_BUFFER_RETURN_ERROR phase=thread_exit errno=%d\n",errno);pb_close_owned(&t->pending);}
 raw_close(t->fd);free(t);
}}
static void initialize_thread(void){if(pthread_key_create(&thread_key,destroy_thread))abort();}
static struct thread_state *thread_state(void){
 pthread_once(&thread_once,initialize_thread);struct thread_state *t=pthread_getspecific(thread_key);if(t)return t;
 t=calloc(1,sizeof(*t));if(!t)return NULL;t->fd=connect_broker(PB_THREAD);if(t->fd<0){free(t);return NULL;}
 int identity_error=socket_identity(t->fd,&t->identity);if(identity_error){raw_close(t->fd);free(t);errno=identity_error;return NULL;}
 if(pthread_setspecific(thread_key,t)){raw_close(t->fd);free(t);errno=ENOMEM;return NULL;}return t;
}
static int exchange(struct thread_state *t,struct pb_message *m){
 uint32_t request_op=m->op,request_code=m->code;
 if(pb_send(t->fd,m)||pb_recv(t->fd,m,0)){int error=errno;fprintf(stderr,"PRIVATE_EXCHANGE_WIRE_ERROR pid=%d tid=%ld fd=%d request_op=%u request_code=%u errno=%d depth=%u\n",getpid(),syscall(SYS_gettid),t->fd,request_op,request_code,error,t->depth);errno=error;return -1;}
 int saved=m->op!=PB_ACK||m->fd_count?EPROTO:m->status;
 if(saved)fprintf(stderr,"PRIVATE_EXCHANGE_RESPONSE_ERROR pid=%d tid=%ld fd=%d request_op=%u request_code=%u response_op=%u event=0x%x status=%d fd_count=%u depth=%u\n",getpid(),syscall(SYS_gettid),t->fd,request_op,request_code,m->op,m->event,m->status,m->fd_count,t->depth);
 pb_close_owned(m);
 if(saved){errno=saved;return -1;}
 return 0;
}
static int return_buffer_lease(struct thread_state *thread,uint64_t token){
 if(!token)return 0;struct pb_message *m=malloc(sizeof(*m));if(!m){errno=ENOMEM;return -1;}
 pb_init(m,PB_FREE_BUFFER);m->buffer_token=token;int result=exchange(thread,m);free(m);return result;
}
static void abandon_received(struct thread_state *thread,struct pb_message *m){
 int saved=errno;if(return_buffer_lease(thread,m->buffer_token))fprintf(stderr,"PRIVATE_BINDER_BUFFER_RETURN_ERROR phase=decode_failure errno=%d\n",errno);pb_close_owned(m);errno=saved;
}
static void *retain_data(const struct pb_message *m,binder_uintptr_t *offsets){
 size_t aligned=(m->size+7u)&~(size_t)7;size_t total=aligned+(size_t)m->objects*sizeof(binder_size_t);
 if(total>PB_DATA+PB_OBJECTS*8u){errno=EOVERFLOW;return NULL;}
 struct buffer *b=malloc(sizeof(*b)+(total?total:8));if(!b)return NULL;b->size=total;b->buffer_token=m->buffer_token;
 memcpy(b->bytes,m->data,m->size);if(aligned>m->size)memset(b->bytes+m->size,0,aligned-m->size);
 if(m->objects)memcpy(b->bytes+aligned,m->offsets,m->objects*sizeof(binder_size_t));
 *offsets=(binder_uintptr_t)(uintptr_t)(b->bytes+aligned);
 pthread_mutex_lock(&buffer_lock);b->next=buffers;buffers=b;pthread_mutex_unlock(&buffer_lock);return b->bytes;
}
static int free_data(struct thread_state *thread,uint64_t pointer){
 pthread_mutex_lock(&buffer_lock);struct buffer **p=&buffers;
 while(*p&&((uint64_t)(uintptr_t)(*p)->bytes!=pointer))p=&(*p)->next;
 if(!*p){pthread_mutex_unlock(&buffer_lock);errno=EINVAL;return -1;}
 struct buffer *b=*p;struct pb_message *message=NULL;
 /* If allocation fails, keep the original retained buffer/token discoverable
  * for a real retry. Do not silently orphan a lease after freeing its memory. */
 if(b->buffer_token){message=malloc(sizeof(*message));if(!message){pthread_mutex_unlock(&buffer_lock);errno=ENOMEM;return -1;}}
 *p=b->next;pthread_mutex_unlock(&buffer_lock);int result=0;
 if(message){pb_init(message,PB_FREE_BUFFER);message->buffer_token=b->buffer_token;result=exchange(thread,message);free(message);}free(b);return result;
}
static int transaction(struct thread_state *t,uint32_t command,const struct binder_transaction_data *b){
 if(b->data_size>PB_DATA||b->offsets_size%sizeof(binder_size_t)||b->offsets_size/sizeof(binder_size_t)>PB_OBJECTS||
    (b->data_size&&!b->data.ptr.buffer)||(b->offsets_size&&!b->data.ptr.offsets)){errno=EMSGSIZE;return -1;}
 struct pb_message *m=calloc(1,sizeof(*m));if(!m)return -1;
 pb_init(m,command==BC_REPLY?PB_REPLY:PB_TX);m->target=b->target.handle;m->code=b->code;m->flags=b->flags;
 m->size=(uint32_t)b->data_size;m->objects=(uint32_t)(b->offsets_size/sizeof(binder_size_t));
 if(m->size)memcpy(m->data,(void*)(uintptr_t)b->data.ptr.buffer,m->size);
 if(m->objects)memcpy(m->offsets,(void*)(uintptr_t)b->data.ptr.offsets,m->objects*sizeof(binder_size_t));
 uint64_t previous=0;
 for(uint32_t i=0;i<m->objects;i++){
  uint64_t off=m->offsets[i];if(off%4||off>m->size||m->size-off<sizeof(struct flat_binder_object)||(i&&off<previous+sizeof(struct flat_binder_object))){free(m);errno=EINVAL;return -1;}
  struct flat_binder_object object;memcpy(&object,m->data+off,sizeof(object));previous=off;
  if(object.hdr.type==BINDER_TYPE_FD){
   struct binder_fd_object fd_object;memcpy(&fd_object,m->data+off,sizeof(fd_object));
   if(fd_object.fd>INT_MAX){free(m);errno=EBADF;return -1;}
   if(m->fd_count>=PB_MAX_FDS){free(m);errno=EMFILE;return -1;}
   m->fds[m->fd_count]=fd_object.fd;fd_object.fd=m->fd_count++;
   memcpy(m->data+off,&fd_object,sizeof(fd_object));
  }else if(object.hdr.type!=BINDER_TYPE_BINDER&&object.hdr.type!=BINDER_TYPE_HANDLE&&object.hdr.type!=BINDER_TYPE_WEAK_BINDER&&object.hdr.type!=BINDER_TYPE_WEAK_HANDLE){uint32_t type=object.hdr.type;free(m);return unsupported("object_type",type);}
 }
 if(command==BC_REPLY){if(!t->depth){free(m);errno=EPROTO;return -1;}m->transaction=t->stack[t->depth-1];}
 int ret=exchange(t,m);free(m);if(!ret&&command==BC_REPLY)t->depth--;return ret;
}
static int write_commands(struct thread_state *t,struct binder_write_read *b){
 const unsigned char *p=(const unsigned char*)(uintptr_t)b->write_buffer;size_t at=0;
 while(at<b->write_size){
  if(b->write_size-at<4){errno=EINVAL;return -1;}uint32_t cmd;memcpy(&cmd,p+at,4);size_t n=_IOC_SIZE(cmd);
  if(n>b->write_size-at-4){errno=EINVAL;return -1;}const unsigned char *arg=p+at+4;int ret=0;
  if(cmd==BC_TRANSACTION||cmd==BC_REPLY){struct binder_transaction_data data;if(n!=sizeof(data)){errno=EINVAL;return -1;}memcpy(&data,arg,sizeof(data));ret=transaction(t,cmd,&data);}
  else if(cmd==BC_FREE_BUFFER){uint64_t ptr=0;memcpy(&ptr,arg,sizeof(binder_uintptr_t));ret=free_data(t,ptr);}
  else{
   struct pb_message *m=calloc(1,sizeof(*m));if(!m)return -1;
   if(cmd==BC_ENTER_LOOPER||cmd==BC_REGISTER_LOOPER||cmd==BC_EXIT_LOOPER){pb_init(m,PB_LOOPER);m->code=cmd;}
   else if(cmd==BC_ACQUIRE||cmd==BC_RELEASE||cmd==BC_INCREFS||cmd==BC_DECREFS){pb_init(m,PB_REF);m->code=cmd;uint32_t handle;memcpy(&handle,arg,4);m->target=handle;}
   else if(cmd==BC_ACQUIRE_DONE||cmd==BC_INCREFS_DONE){pb_init(m,PB_REF);m->code=cmd;struct binder_ptr_cookie pair;memcpy(&pair,arg,sizeof(pair));m->ptr=pair.ptr;m->cookie=pair.cookie;}
   else if(cmd==BC_REQUEST_DEATH_NOTIFICATION||cmd==BC_CLEAR_DEATH_NOTIFICATION){pb_init(m,PB_REF);m->code=cmd;struct binder_handle_cookie pair;memcpy(&pair,arg,sizeof(pair));m->target=pair.handle;m->cookie=pair.cookie;}
   else if(cmd==BC_DEAD_BINDER_DONE){pb_init(m,PB_REF);m->code=cmd;memcpy(&m->cookie,arg,sizeof(binder_uintptr_t));}
   else{free(m);return unsupported("write_command",cmd);}
   ret=exchange(t,m);free(m);
  }
  if(ret)return ret;at+=4+n;b->write_consumed=at;
 }
 return 0;
}
static int patch_received_fds(struct pb_message *m){
 if(pb_check_fd_objects(m)){errno=EPROTO;return -1;}
 for(uint32_t i=0;i<m->objects;i++){
  unsigned char *bytes=m->data+m->offsets[i];
  struct binder_fd_object object;
  memcpy(&object,bytes,sizeof(object));
  if(object.hdr.type!=BINDER_TYPE_FD)continue;
  object.fd=(uint32_t)m->fds[object.fd];
  memcpy(bytes,&object,sizeof(object));
 }
 return 0;
}
static int read_event(struct thread_state *t,struct binder_write_read *b){
 struct pb_message *m=malloc(sizeof(*m));if(!m)return -1;
 if(t->has_pending){*m=t->pending;t->pending.fd_owned=0;t->has_pending=0;}
 else{
  int control=atomic_load(&private_fd);if(control>=0){struct pb_message *notify=malloc(sizeof(*notify));if(notify){while(pb_recv(control,notify,MSG_DONTWAIT)==0)pb_close_owned(notify);free(notify);}}
  pb_init(m,PB_READ);
  int flags=control>=0?(int)syscall(SYS_fcntl,control,F_GETFL,0):-1;
  if(flags>=0&&(flags&O_NONBLOCK))m->flags=PB_READ_NONBLOCK;
  if(pb_send(t->fd,m)||pb_recv(t->fd,m,0)){free(m);return -1;}
  if(m->op==PB_ACK&&m->status==EAGAIN&&!m->fd_count){pb_close_owned(m);free(m);errno=EAGAIN;return -1;}
  if(m->op!=PB_EVENT){pb_close_owned(m);free(m);errno=EPROTO;return -1;}
 }
 if(m->event==BR_REPLY&&guest_boot_environment("KEAL_VM_BINDER_TRACE")){fprintf(stderr,"PRIVATE_REPLY bytes=%u objects=%u flags=0x%x\n",m->size,m->objects,m->flags);fflush(stderr);}
 unsigned char payload[sizeof(struct binder_transaction_data)];size_t n=0;memset(payload,0,sizeof(payload));
 if(m->event==BR_TRANSACTION||m->event==BR_REPLY){
  n=sizeof(struct binder_transaction_data);
  if(b->read_size<4+n)goto too_small;
  struct binder_transaction_data data;memset(&data,0,sizeof(data));
  data.target.ptr=m->ptr;data.cookie=m->cookie;data.code=m->code;data.flags=m->flags;data.sender_pid=(pid_t)m->pid;data.sender_euid=(uid_t)m->uid;
  data.data_size=m->size;data.offsets_size=(binder_size_t)m->objects*sizeof(binder_size_t);
  int sync=m->event==BR_TRANSACTION&&!(m->flags&TF_ONE_WAY);
  if(sync&&t->depth>=sizeof(t->stack)/sizeof(t->stack[0])){
   abandon_received(t,m);free(m);errno=EOVERFLOW;return -1;
  }
  if(patch_received_fds(m)){abandon_received(t,m);free(m);return -1;}
  void *bytes=retain_data(m,&data.data.ptr.offsets);
  if(!bytes){abandon_received(t,m);free(m);return -1;}
  data.data.ptr.buffer=(binder_uintptr_t)(uintptr_t)bytes;
  if(sync)t->stack[t->depth++]=m->transaction;
  /* Libbinder's Parcel closes flat FDs before its release callback. From
   * delivery onward BC_FREE_BUFFER must release memory only. */
  m->fd_owned=0;
  memcpy(payload,&data,n);
 }else if(m->event==BR_INCREFS||m->event==BR_ACQUIRE||m->event==BR_RELEASE||m->event==BR_DECREFS){struct binder_ptr_cookie pair={m->ptr,m->cookie};n=sizeof(pair);memcpy(payload,&pair,n);if(guest_boot_environment("KEAL_VM_BINDER_TRACE")||m->event==BR_INCREFS||m->event==BR_ACQUIRE){fprintf(stderr,"PRIVATE_BINDER_NODE_EVENT event=0x%x ptr_nonzero=%u cookie_nonzero=%u pid=%u desktop_verified=no\n",m->event,(unsigned)(pair.ptr!=0),(unsigned)(pair.cookie!=0),(unsigned)getpid());fflush(stderr);}}
 else if(m->event==BR_DEAD_BINDER||m->event==BR_CLEAR_DEATH_NOTIFICATION_DONE){n=sizeof(binder_uintptr_t);memcpy(payload,&m->cookie,n);}
 else if(m->event!=BR_TRANSACTION_COMPLETE&&m->event!=BR_FAILED_REPLY&&m->event!=BR_DEAD_REPLY&&m->event!=BR_SPAWN_LOOPER&&m->event!=BR_NOOP){uint32_t cmd=m->event;pb_close_owned(m);free(m);return unsupported("read_event",cmd);}
 if(b->read_size<4+n)goto too_small;
 memcpy((void*)(uintptr_t)b->read_buffer,&m->event,4);if(n)memcpy((unsigned char*)(uintptr_t)b->read_buffer+4,payload,n);b->read_consumed=4+n;pb_close_owned(m);free(m);return 0;
too_small:t->pending=*m;m->fd_owned=0;t->has_pending=1;free(m);errno=ENOSPC;return -1;
}
/* The guest is arm64-only. The public variadic symbol receives its third
 * argument in x2. Forward that register as-is for both legacy ioctl numbers
 * (such as FIONREAD) and encoded requests. Commands without an argument
 * ignore x2, without a C va_arg read when the caller supplied no argument. */
#if !defined(__aarch64__)
#error The guest ioctl ABI adapter requires AArch64
#endif
int guest_ioctl(int fd,int operation,uintptr_t raw_arg) __asm__("ioctl");
int guest_ioctl(int fd,int operation,uintptr_t raw_arg){
 unsigned long request=(uint32_t)operation;
 int ashmem_handled=0;
 int ashmem_result=guest_ashmem_ioctl(fd,request,raw_arg,&ashmem_handled);
 if(ashmem_handled)return ashmem_result;
 int hidl_handled=0;int hidl_result=private_hidl_ioctl(fd,request,raw_arg,&hidl_handled);
 if(hidl_handled)return hidl_result;
 void *arg=(void*)raw_arg;
 if(fd!=atomic_load(&private_fd)||fd<0)return (int)syscall(SYS_ioctl,fd,request,raw_arg);
 if(request==BINDER_VERSION){if(!arg){errno=EFAULT;return -1;}((struct binder_version*)arg)->protocol_version=BINDER_CURRENT_PROTOCOL_VERSION;return 0;}
 if(request==BINDER_ENABLE_ONEWAY_SPAM_DETECTION){fprintf(stderr,"PRIVATE_BINDER_OPTIONAL_UNAVAILABLE feature=oneway_spam_detection\n");errno=ENOTSUP;return -1;}
 struct thread_state *t=thread_state();if(!t)return -1;
 if(request==BINDER_WRITE_READ){struct binder_write_read *b=arg;if(!b||(b->write_size&&!b->write_buffer)||(b->read_size&&!b->read_buffer)){errno=EFAULT;return -1;}b->write_consumed=b->read_consumed=0;
  if(write_commands(t,b)){int saved=errno;fprintf(stderr,"PRIVATE_BINDER_IO_ERROR write errno=%d consumed=%llu size=%llu\n",saved,(unsigned long long)b->write_consumed,(unsigned long long)b->write_size);errno=saved;return -1;}
  int result=b->read_size?read_event(t,b):0;if(result&&errno!=EAGAIN){int saved=errno;fprintf(stderr,"PRIVATE_BINDER_IO_ERROR read errno=%d read_size=%llu\n",saved,(unsigned long long)b->read_size);errno=saved;}return result;
 }
 struct pb_message *m=calloc(1,sizeof(*m));if(!m)return -1;int ret;
 if(request==BINDER_SET_MAX_THREADS){pb_init(m,PB_CONFIG);m->target=arg?*(uint32_t*)arg:UINT32_MAX;ret=exchange(t,m);}
 else if(request==BINDER_GET_NODE_INFO_FOR_REF){struct binder_node_info_for_ref *info=arg;if(!info){free(m);errno=EFAULT;return -1;}pb_init(m,PB_QUERY);m->target=info->handle;ret=exchange(t,m);if(!ret){info->strong_count=(uint32_t)m->target;info->weak_count=0;}}
 else if(request==BINDER_THREAD_EXIT){free(m);pthread_setspecific(thread_key,NULL);destroy_thread(t);return 0;}
 else if(request==BINDER_GET_EXTENDED_ERROR){free(m);return unsupported("extended_error_query",(uint32_t)request);}
 else {free(m);return unsupported("ioctl",(uint32_t)request);}
 free(m);return ret;
}
void *mmap(void *address,size_t size,int protection,int flags,int fd,off_t offset){
 if(fd==atomic_load(&private_fd)&&fd>=0){if(offset||size>16*1024*1024){errno=EINVAL;return MAP_FAILED;}fd=-1;flags=(flags&~MAP_SHARED)|MAP_PRIVATE|MAP_ANONYMOUS;}
 else if(private_hidl_is_fd(fd)){if(offset||size>16*1024*1024){errno=EINVAL;return MAP_FAILED;}fd=-1;flags=(flags&~MAP_SHARED)|MAP_PRIVATE|MAP_ANONYMOUS;}
 int effective=protection;
 int ashmem=guest_ashmem_filter_fd_prot(fd,&effective);
 if(ashmem<0)return MAP_FAILED;
 if(ashmem>0)protection=effective;
 return (void*)(intptr_t)syscall(SYS_mmap,address,size,protection,flags,fd,offset);
}
void *pb_mmap64(void*,size_t,int,int,int,off_t) __asm__("mmap64");
void *pb_mmap64(void *a,size_t n,int p,int f,int fd,off_t o){return mmap(a,n,p,f,fd,o);}
int mprotect(void *address,size_t size,int protection){
 if(guest_ashmem_filter_range_prot(address,size,&protection)<0)return -1;
 return (int)syscall(SYS_mprotect,address,size,protection);
}
#ifdef SYS_pkey_mprotect
int pkey_mprotect(void *address,size_t size,int protection,int key){
 if(guest_ashmem_filter_range_prot(address,size,&protection)<0)return -1;
 return (int)syscall(SYS_pkey_mprotect,address,size,protection,key);
}
#endif
int close(int fd){
 if(fd==atomic_load(&private_fd)&&fd>=0){
  pthread_mutex_lock(&connection_lock);
  if(fd==atomic_load(&private_fd)){atomic_store(&private_fd,-1);int result=raw_close(fd);pthread_mutex_unlock(&connection_lock);return result;}
  pthread_mutex_unlock(&connection_lock);
 }
 (void)private_hidl_close(fd);return raw_close(fd);
}
