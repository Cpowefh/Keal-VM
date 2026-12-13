/* Original Keal-VM private Binder transport. No host Binder descriptor.
 * FD-bearing transactions use authenticated SOCK_SEQPACKET ancillary data;
 * the Binder parcel carries an index into that per-message FD vector.
 */
#ifndef KEAL_VM_PRIVATE_BINDER_H
#define KEAL_VM_PRIVATE_BINDER_H
#define _GNU_SOURCE 1
#include <errno.h>
#include <stdint.h>
#include <linux/android/binder.h>
#include <limits.h>
#include <stddef.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#define PB_MAGIC 0x56425031u
#define PB_VERSION 3u
#define PB_DATA 49152u
#define PB_OBJECTS 256u
#define PB_MAX_FDS 64u
#define PB_TOKEN 32u
#define PB_CLIENTS 128
#define PB_HANDLES 1024
#define PB_SERVICES 256
#define PB_NODES 2048
#define PB_PENDING 1024
#define PB_QUEUE_LIMIT 1024

enum {PB_HELLO=1,PB_ACK,PB_READ,PB_TX,PB_REPLY,PB_REF,PB_LOOPER,PB_QUERY,PB_CONFIG,PB_EVENT,PB_NOTIFY,PB_FREE_BUFFER};
enum {PB_CONTROL=1,PB_THREAD=2};
/* PB_READ flags only: explicit per-request driver O_NONBLOCK semantics. */
#define PB_READ_NONBLOCK 1u
struct pb_message {
 uint32_t magic,version,op,event;
 int32_t status;
 uint32_t code,flags,size,objects,pid,uid,kind;
 uint32_t fd_count,fd_reserved;
 uint64_t transaction,target,ptr,cookie,buffer_token;
 uint64_t offsets[PB_OBJECTS];
 unsigned char data[PB_DATA];
 int32_t fds[PB_MAX_FDS];
 uint64_t fd_owned;
};
static inline void pb_init(struct pb_message *m,uint32_t op){memset(m,0,sizeof(*m));m->magic=PB_MAGIC;m->version=PB_VERSION;m->op=op;}
static inline int pb_valid(const struct pb_message *m){return m->magic==PB_MAGIC&&m->version==PB_VERSION&&m->size<=PB_DATA&&m->objects<=PB_OBJECTS&&m->fd_count<=PB_MAX_FDS;}
static inline void pb_close_owned(struct pb_message *m){
 if(!m)return;
 for(uint32_t i=0;i<m->fd_count&&i<PB_MAX_FDS;i++)if(m->fd_owned&(UINT64_C(1)<<i)){close(m->fds[i]);m->fds[i]=-1;}
 m->fd_owned=0;
}
/* Each FD object owns one entry in the ancillary vector. The parcel carries
 * indexes so that a sender's descriptor numbers never acquire meaning here. */
static inline int pb_check_fd_objects(const struct pb_message *m){
 _Static_assert(sizeof(struct flat_binder_object)==sizeof(struct binder_fd_object),"Binder object ABI");
 uint64_t end=0, seen=0;
 for(uint32_t i=0;i<m->objects;i++){
  uint64_t off=m->offsets[i];
  if(off%4||off<end||off>m->size||m->size-off<sizeof(struct flat_binder_object))return -1;
  end=off+sizeof(struct flat_binder_object);
  struct binder_fd_object object;
  memcpy(&object,m->data+off,sizeof(object));
  if(object.hdr.type!=BINDER_TYPE_FD)continue;
  if(object.fd>=m->fd_count)return -1;
  uint64_t bit=UINT64_C(1)<<object.fd;
  if(seen&bit)return -1;
  seen|=bit;
 }
 uint64_t expected=m->fd_count==PB_MAX_FDS?UINT64_MAX:(UINT64_C(1)<<m->fd_count)-1;
 return seen==expected?0:-1;
}
static inline int pb_send(int fd,const struct pb_message *m){
 if(!m||m->fd_count>PB_MAX_FDS){errno=EINVAL;return -1;}
 const size_t wire_bytes=offsetof(struct pb_message,fds);
 unsigned char local_fields[sizeof(*m)-offsetof(struct pb_message,fds)]={0};
 struct iovec io[]={{(void*)m,wire_bytes},{local_fields,sizeof(local_fields)}};
 union {struct cmsghdr aligned; unsigned char bytes[CMSG_SPACE(sizeof(int)*PB_MAX_FDS)];} control={0};
 struct msghdr msg={0};msg.msg_iov=io;msg.msg_iovlen=2;
 if(m->fd_count){
  msg.msg_control=control.bytes;msg.msg_controllen=CMSG_SPACE(sizeof(int)*m->fd_count);
  struct cmsghdr *c=CMSG_FIRSTHDR(&msg);c->cmsg_level=SOL_SOCKET;c->cmsg_type=SCM_RIGHTS;c->cmsg_len=CMSG_LEN(sizeof(int)*m->fd_count);
  memcpy(CMSG_DATA(c),m->fds,sizeof(int)*m->fd_count);
 }
 ssize_t n;do{n=sendmsg(fd,&msg,MSG_NOSIGNAL);}while(n<0&&errno==EINTR);
 if(n==(ssize_t)sizeof(*m))return 0;
 if(n>=0)errno=EIO;
 return -1;
}
static inline int pb_recv(int fd,struct pb_message *m,int flags){
 if(!m){errno=EFAULT;return -1;}
 struct iovec io={m,sizeof(*m)};
 union {struct cmsghdr aligned; unsigned char bytes[CMSG_SPACE(sizeof(int)*PB_MAX_FDS)];} control={0};
 struct msghdr msg={0};msg.msg_iov=&io;msg.msg_iovlen=1;msg.msg_control=control.bytes;msg.msg_controllen=sizeof(control.bytes);
 ssize_t n;do{n=recvmsg(fd,&msg,flags|MSG_CMSG_CLOEXEC);}while(n<0&&errno==EINTR);
 m->fd_owned=0;
 if(n<0)return -1;
 if(!n){errno=EPIPE;return -1;}
 int received_fds[PB_MAX_FDS];uint32_t received=0;int malformed=0;
 for(struct cmsghdr *c=CMSG_FIRSTHDR(&msg);c;c=CMSG_NXTHDR(&msg,c)){
  if(c->cmsg_level!=SOL_SOCKET||c->cmsg_type!=SCM_RIGHTS){malformed=1;continue;}
  if(c->cmsg_len<CMSG_LEN(0)){malformed=1;continue;}
  size_t bytes=c->cmsg_len-CMSG_LEN(0);
  if(bytes%sizeof(int)){malformed=1;bytes-=bytes%sizeof(int);}
  size_t count=bytes/sizeof(int);
  for(size_t i=0;i<count;i++){
   int value=-1;memcpy(&value,(unsigned char*)CMSG_DATA(c)+i*sizeof(int),sizeof(value));
   if(received<PB_MAX_FDS)received_fds[received++]=value;
   else{close(value);malformed=1;}
  }
 }
 uint32_t wire_count=(n==(ssize_t)sizeof(*m))?m->fd_count:UINT32_MAX;
 if((msg.msg_flags&(MSG_TRUNC|MSG_CTRUNC))||n!=(ssize_t)sizeof(*m)||!pb_valid(m)||wire_count!=received)malformed=1;
 if(malformed){for(uint32_t i=0;i<received;i++)close(received_fds[i]);
#ifdef KEAL_VM_TRACE_WIRE_FAILURE
  dprintf(2,"PRIVATE_WIRE_MALFORMED fd=%d n=%ld expected=%zu msg_flags=0x%x magic=0x%x version=%u size=%u objects=%u wire_fds=%u actual_fds=%u\n",fd,(long)n,sizeof(*m),msg.msg_flags,m->magic,m->version,m->size,m->objects,wire_count,received);
#endif
  errno=EPROTO;return -1;}
 m->fd_count=received;m->fd_reserved=0;
 memset(m->fds,0,sizeof(m->fds));
 for(uint32_t i=0;i<received;i++){m->fds[i]=received_fds[i];m->fd_owned|=UINT64_C(1)<<i;}
 return 0;
}
static inline int pb_address(const char *name,struct sockaddr_un *address,socklen_t *length){
 if(!name||!*name||strlen(name)>sizeof(address->sun_path)-2){errno=ENAMETOOLONG;return -1;}
 memset(address,0,sizeof(*address));address->sun_family=AF_UNIX;address->sun_path[0]=0;memcpy(address->sun_path+1,name,strlen(name));*length=(socklen_t)(offsetof(struct sockaddr_un,sun_path)+1+strlen(name));return 0;
}
int private_binder_open(const char *path,int flags);
int private_hidl_open(const char *path,int flags);
int private_hidl_ioctl(int fd,unsigned long request,uintptr_t argument,int *handled);
int private_hidl_close(int fd);
int private_hidl_is_fd(int fd);
int private_binder_transport_status(void);
int private_binder_probe(void);
const char *guest_boot_environment(const char *name);
#endif
