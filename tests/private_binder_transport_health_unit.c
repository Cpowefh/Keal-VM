/* Exact production fd-health observer; socketpair tests, no Android service. */
#define _GNU_SOURCE 1
#include "../host-app/src/main/cpp/private_binder_client.c"
#include <assert.h>
#include <dirent.h>
const char *guest_boot_environment(const char *name){return getenv(name);}
static unsigned descriptors(void){DIR *dir=opendir("/proc/self/fd");assert(dir);unsigned n=0;while(readdir(dir))n++;closedir(dir);return n;}
static void attach_control(int pair[2]){assert(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,pair));assert(!socket_identity(pair[0],&control_identity));atomic_store(&private_fd,pair[0]);}
static void drop_control(int pair[2]){atomic_store(&private_fd,-1);raw_close(pair[0]);raw_close(pair[1]);}
int main(void){
 unsigned baseline=descriptors(),checks=0;assert(private_binder_transport_status()==ENOTCONN);checks++;
 int control[2];attach_control(control);
 for(unsigned i=0;i<1000;i++){assert(!private_binder_transport_status());checks++;}assert(descriptors()==baseline+2);
 assert(send(control[1],"health-must-not-consume",22,MSG_NOSIGNAL)==22);assert(!private_binder_transport_status());checks++;
 char data[32];assert(recv(control[0],data,sizeof(data),MSG_DONTWAIT)==22&&!memcmp(data,"health-must-not-consume",22));checks++;
 assert(!raw_close(control[1]));assert(private_binder_transport_status()==ENOTCONN);checks++;atomic_store(&private_fd,-1);raw_close(control[0]);
 attach_control(control);assert(!raw_close(control[0]));assert(private_binder_transport_status()==EBADF);checks++;atomic_store(&private_fd,-1);raw_close(control[1]);
 attach_control(control);int old=control[0];assert(!raw_close(old));int replacement[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,replacement));
 if(replacement[0]!=old){assert(dup2(replacement[0],old)==old);raw_close(replacement[0]);}assert(private_binder_transport_status()==ESTALE);checks++;
 atomic_store(&private_fd,-1);raw_close(old);raw_close(replacement[1]);raw_close(control[1]);
 attach_control(control);int thread_pair[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,thread_pair));struct thread_state *t=calloc(1,sizeof(*t));assert(t);t->fd=thread_pair[0];assert(!socket_identity(t->fd,&t->identity));assert(!pthread_setspecific(thread_key,t));
 assert(!private_binder_transport_status());checks++;assert(!raw_close(thread_pair[1]));assert(private_binder_transport_status()==ENOTCONN);checks++;
 assert(!pthread_setspecific(thread_key,NULL));destroy_thread(t);assert(!private_binder_transport_status());checks++;drop_control(control);
 attach_control(control);int invalid=open("/dev/null",O_RDONLY|O_CLOEXEC);assert(invalid>=0);int saved=control[0];atomic_store(&private_fd,invalid);assert(private_binder_transport_status()==ENOTSOCK);checks++;atomic_store(&private_fd,saved);raw_close(invalid);drop_control(control);
 assert(descriptors()==baseline);
 printf("PRIVATE_BINDER_TRANSPORT_HEALTH_OK checks=%u no_descriptor_growth=yes closed_fd_EBADF=yes reused_fd_ESTALE=yes non_socket_rejected=yes control_and_TLS_peer_death_detected=yes pending_messages_not_consumed=yes no_reconnect=yes no_host_binder=yes unit_only=yes\n",checks);return 0;
}
