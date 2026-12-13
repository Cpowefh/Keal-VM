/* Production client decoder/TLS buffer ownership unit; real socketpair peer
 * only records FREE_BUFFER, no Android service or readiness is simulated. */
#define _GNU_SOURCE 1
#include "../host-app/src/main/cpp/private_binder_client.c"
#include <assert.h>
#include <dirent.h>
#include <sys/socket.h>
const char *guest_boot_environment(const char *name){return getenv(name);}
struct peer {int fd;unsigned frees;uint64_t expected;};
static void *reply_peer(void *opaque){struct peer *peer=opaque;struct pb_message *m=malloc(sizeof(*m));assert(m);while(pb_recv(peer->fd,m,0)==0){assert(m->op==PB_FREE_BUFFER&&m->buffer_token==peer->expected&&!m->fd_count);peer->frees++;pb_init(m,PB_ACK);assert(!pb_send(peer->fd,m));}free(m);close(peer->fd);return NULL;}
static unsigned descriptors(void){DIR *d=opendir("/proc/self/fd");assert(d);unsigned n=0;while(readdir(d))n++;closedir(d);return n;}
static struct thread_state *start(struct peer *peer,pthread_t *worker,uint64_t token){int pair[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,pair));*peer=(struct peer){.fd=pair[1],.expected=token};assert(!pthread_create(worker,NULL,reply_peer,peer));struct thread_state *t=calloc(1,sizeof(*t));assert(t);t->fd=pair[0];return t;}
static void pending(struct thread_state *t,uint32_t event,uint64_t token){t->has_pending=1;pb_init(&t->pending,PB_EVENT);t->pending.event=event;t->pending.buffer_token=token;}
int main(void){
 unsigned base=descriptors(),cases=0;struct peer peer;pthread_t worker;struct thread_state *t;struct pb_message *m=calloc(1,sizeof(*m));assert(m);
 t=start(&peer,&worker,11);pb_init(m,PB_EVENT);m->event=BR_REPLY;m->buffer_token=11;m->size=4;memcpy(m->data,"data",4);binder_uintptr_t offsets;void *data=retain_data(m,&offsets);assert(data&&buffers&&memcmp(data,"data",4)==0);assert(!free_data(t,(uintptr_t)data)&&!buffers);assert(free_data(t,(uintptr_t)data)==-1&&errno==EINVAL);destroy_thread(t);assert(!pthread_join(worker,NULL)&&peer.frees==1);cases+=2;
 t=start(&peer,&worker,12);pending(t,BR_REPLY,12);uint32_t tiny=0;struct binder_write_read read={.read_size=4,.read_buffer=(uintptr_t)&tiny};assert(read_event(t,&read)==-1&&errno==ENOSPC&&t->has_pending&&t->pending.buffer_token==12);destroy_thread(t);assert(!pthread_join(worker,NULL)&&peer.frees==1);cases++;
 t=start(&peer,&worker,13);pending(t,BR_REPLY,13);int fd=open("/dev/null",O_RDONLY|O_CLOEXEC);assert(fd>=0);t->pending.fd_count=1;t->pending.fds[0]=fd;t->pending.fd_owned=1;assert(read_event(t,&read)==-1&&errno==ENOSPC);destroy_thread(t);assert(fcntl(fd,F_GETFD)==-1&&errno==EBADF);assert(!pthread_join(worker,NULL)&&peer.frees==1);cases++;
 t=start(&peer,&worker,14);pending(t,BR_TRANSACTION,14);t->depth=64;unsigned char buffer[4096];read=(struct binder_write_read){.read_size=sizeof(buffer),.read_buffer=(uintptr_t)buffer};assert(read_event(t,&read)==-1&&errno==EOVERFLOW&&!t->has_pending);destroy_thread(t);assert(!pthread_join(worker,NULL)&&peer.frees==1);cases++;
 t=start(&peer,&worker,15);pending(t,BR_REPLY,15);t->pending.objects=1;t->pending.size=sizeof(struct binder_fd_object);struct binder_fd_object bad={.hdr={.type=BINDER_TYPE_FD},.fd=0};memcpy(t->pending.data,&bad,sizeof(bad));assert(read_event(t,&read)==-1&&errno==EPROTO&&!t->has_pending);destroy_thread(t);assert(!pthread_join(worker,NULL)&&peer.frees==1);cases++;
 t=start(&peer,&worker,16);pb_init(m,PB_EVENT);m->buffer_token=16;data=retain_data(m,&offsets);assert(data);destroy_thread(t);assert(!pthread_join(worker,NULL)&&peer.frees==0&&buffers);t=start(&peer,&worker,16);assert(!free_data(t,(uintptr_t)data)&&!buffers);destroy_thread(t);assert(!pthread_join(worker,NULL)&&peer.frees==1);cases++;
 t=start(&peer,&worker,0);pb_init(m,PB_EVENT);data=retain_data(m,&offsets);assert(data&&!free_data(t,(uintptr_t)data));destroy_thread(t);assert(!pthread_join(worker,NULL)&&peer.frees==0);cases++;
 free(m);assert(descriptors()==base);printf("PRIVATE_BINDER_CLIENT_BUFFER_UNIT_OK cases=%u retained_and_double_free=yes short_read_keeps_real_token=yes pending_TLS_exit_returns_lease_and_FD=yes overflow_and_bad_FD_return_lease=yes delivered_buffer_can_outlive_thread=yes exact_FD_baseline=yes unit_fixture=yes desktop_verified=no\n",cases);return 0;
}
