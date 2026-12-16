/* The pinned HWC1 driver requests CLIENT for a connected output. This private
 * consumer receives its actual framebuffer FD, not a synthetic CLIENT result.
 * The driver is synchronous: send 64 bytes, send one FD, wait for ACK. We
 * take ownership before ACK; the Binder caller checks the active target and
 * forwards the received FD after the real present fence. Never take the
 * backend lock here: presentDisplay holds it while waiting for our ACK. */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdint.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/un.h>
#define CPU_STREAM_PROFILE "redroid-cpu-stream-rgba-v2"
#define CPU_STREAM_PATH "/ipc/hwcomposer.sock"
struct cpu_stream {
 int fd,pending;
 pthread_t thread;
 pthread_mutex_t lock;
 struct native_handle_wire wire;
};
static int cpu_stream_parent(void){
 const char *root=guest_boot_environment("KEAL_VM_GUEST_ROOT");
 if(!root||!*root||strlen(root)+sizeof(CPU_STREAM_PATH)>sizeof(((struct sockaddr_un*)0)->sun_path))return ENAMETOOLONG;
 if(mkdir("/ipc",0700)&&errno!=EEXIST)return errno;
 int dir=open("/ipc",O_DIRECTORY|O_RDONLY|O_CLOEXEC|O_NOFOLLOW);
 if(dir<0)return errno;
 struct stat st;int result=0;
 if(fstat(dir,&st)||st.st_uid!=getuid()||(st.st_mode&0077))result=EACCES;
 else if(!fstatat(dir,"hwcomposer.sock",&st,AT_SYMLINK_NOFOLLOW)){
  /* Only a stale owned socket in a supervisor-locked root may be replaced. */
  if(!S_ISSOCK(st.st_mode)||st.st_uid!=getuid())result=EEXIST;
 }else if(errno!=ENOENT)result=errno;
 close(dir);return result;
}
static int cpu_stream_read_handle(int fd,struct native_handle_wire *wire){
 size_t offset=0;
 while(offset<sizeof(*wire)){
  ssize_t n=recv(fd,(char*)wire+offset,sizeof(*wire)-offset,0);
  if(n<0&&errno==EINTR)continue;
  if(n<=0)return -1;
  offset+=(size_t)n;
 }
 char byte;struct iovec iov={&byte,1};
 union {struct cmsghdr align;unsigned char bytes[CMSG_SPACE(4*sizeof(int))];} control={0};
 struct msghdr msg={.msg_iov=&iov,.msg_iovlen=1,.msg_control=control.bytes,.msg_controllen=sizeof(control)};
 ssize_t n;do n=recvmsg(fd,&msg,MSG_CMSG_CLOEXEC);while(n<0&&errno==EINTR);
 if(n!=1)return -1;
 int received=-1,bad=msg.msg_flags&(MSG_TRUNC|MSG_CTRUNC);
 for(struct cmsghdr *c=CMSG_FIRSTHDR(&msg);c;c=CMSG_NXTHDR(&msg,c)){
  if(c->cmsg_level!=SOL_SOCKET||c->cmsg_type!=SCM_RIGHTS||c->cmsg_len<CMSG_LEN(0)){bad=1;continue;}
  size_t length=c->cmsg_len-CMSG_LEN(0);if(length!=sizeof(int))bad=1;
  for(size_t off=0;off+sizeof(int)<=length;off+=sizeof(int)){
   int value;memcpy(&value,CMSG_DATA(c)+off,sizeof(value));
   if(received<0)received=value;else{bad=1;close(value);}
  }
 }
 if(received<0)return -1;
 struct stat st;
 if(bad||wire->version!=12||wire->fds!=1||wire->ints!=8||wire->data[1]!=0x03141592||
    wire->data[3]<=0||wire->data[4]<0||wire->data[4]>=wire->data[3]||
    wire->data[9]||wire->data[10]||wire->data[11]||wire->data[12]||
    fstat(received,&st)||!S_ISREG(st.st_mode)||st.st_uid!=getuid()||st.st_size<wire->data[3]){
  close(received);return -1;
 }
 wire->data[0]=received;return received;
}
static void *cpu_stream_reader(void *opaque){
 struct cpu_stream *s=opaque;
 for(;;){
  struct pollfd pollfd={.fd=s->fd,.events=POLLIN};int ready=poll(&pollfd,1,-1);
  if(ready<0&&errno==EINTR)continue;
  if(ready<=0||!(pollfd.revents&POLLIN))break;
  struct native_handle_wire wire;int received=cpu_stream_read_handle(s->fd,&wire);
  if(received<0)break;
  pthread_mutex_lock(&s->lock);
  if(s->pending>=0){pthread_mutex_unlock(&s->lock);close(received);break;}
  s->pending=received;s->wire=wire;
  pthread_mutex_unlock(&s->lock);
  ssize_t n;do n=send(s->fd,"ACK",3,MSG_NOSIGNAL);while(n<0&&errno==EINTR);
  if(n!=3)break;
 }
 shutdown(s->fd,SHUT_RDWR);return NULL;
}
static int cpu_stream_start(struct cpu_stream *s,const void *module){
 Dl_info image;
 if(guest_redroid_stream_validate_module(module)||!dladdr(module,&image))return ENOTSUP;
 int fd=socket(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0);if(fd<0)return errno;
 struct sockaddr_un addr={.sun_family=AF_UNIX,.sun_path=CPU_STREAM_PATH};
 struct ucred peer;socklen_t len=sizeof(peer);struct timeval timeout={.tv_sec=2};
 if(setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout))||setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof(timeout))||
    connect(fd,(struct sockaddr*)&addr,offsetof(struct sockaddr_un,sun_path)+sizeof(CPU_STREAM_PATH))||
    getsockopt(fd,SOL_SOCKET,SO_PEERCRED,&peer,&len)){int error=errno;close(fd);return error;}
 if(len!=sizeof(peer)||peer.pid!=getpid()||peer.uid!=getuid()){close(fd);return EACCES;}
 /* Read-only observation used by the pinned stream integration probe: a
  * completed connect alone does not mean the original accept loop ran. */
 const unsigned char *connected=(const unsigned char*)image.dli_fbase+0xe4a0;
 for(unsigned i=0;i<1000&&!__atomic_load_n(connected,__ATOMIC_ACQUIRE);i++)usleep(1000);
 if(__atomic_load_n(connected,__ATOMIC_ACQUIRE)!=1){close(fd);return ETIMEDOUT;}
 /* Remove the name as soon as the original driver accepts the local peer. */
 if(unlink(CPU_STREAM_PATH)){int error=errno;close(fd);return error;}
 int error=pthread_mutex_init(&s->lock,NULL);if(error){close(fd);return error;}
 s->pending=-1;s->fd=fd;error=pthread_create(&s->thread,NULL,cpu_stream_reader,s);
 if(error){close(fd);s->fd=-1;pthread_mutex_destroy(&s->lock);return error;}
 fprintf(stderr,"GUEST_COMPOSER_CPU_STREAM_CONNECTED original_HWC_peer=yes same_process=yes client_composition_forced=no\n");return 0;
}
static void cpu_stream_stop(struct cpu_stream *s){
 if(s->fd<0)return;
 shutdown(s->fd,SHUT_RDWR);if(pthread_join(s->thread,NULL))abort();
 if(s->pending>=0)close(s->pending);
 close(s->fd);s->fd=-1;pthread_mutex_destroy(&s->lock);
 fprintf(stderr,"GUEST_COMPOSER_CPU_STREAM_CLOSED reader_joined=yes\n");
}
/* Called only by the serialized presenter after the original HAL returns. */
static int cpu_stream_take(struct cpu_stream *s,const struct native_handle_wire *target){
 pthread_mutex_lock(&s->lock);int received=s->pending;s->pending=-1;struct native_handle_wire wire=s->wire;pthread_mutex_unlock(&s->lock);
 if(received<0)return -1;
 struct stat a,b;
 if(!target||memcmp(&wire.data[1],&target->data[1],8*sizeof(int32_t))||
    fstat(received,&a)||fstat(target->data[0],&b)||a.st_dev!=b.st_dev||a.st_ino!=b.st_ino||a.st_size!=b.st_size){close(received);return -1;}
 return received;
}
