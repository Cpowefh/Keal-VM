/* Private HWC envelope and FD ownership, not a hardware-pixel claim. */
#define _GNU_SOURCE 1
#include <assert.h>
#include <dirent.h>
#include <dlfcn.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
struct native_handle_wire {int32_t version,fds,ints,data[13];};
static const char *guest_boot_environment(const char *key){(void)key;return NULL;}
static int guest_redroid_stream_validate_module(const void *module){(void)module;return -1;}
#include "guest_composer_cpu_stream.inc"
static unsigned fds(void){
 DIR *d=opendir("/proc/self/fd");assert(d);unsigned n=0;while(readdir(d))n++;assert(!closedir(d));return n;
}
static void send_handle(int fd,const struct native_handle_wire *wire,int file,unsigned count){
 assert(count<=8);assert(send(fd,wire,16,MSG_NOSIGNAL)==16);
 assert(send(fd,(const char*)wire+16,48,MSG_NOSIGNAL)==48);
 char byte=0;struct iovec iov={&byte,1};
 union {struct cmsghdr alignment;unsigned char bytes[CMSG_SPACE(8*sizeof(int))];} control={0};
 struct msghdr msg={.msg_iov=&iov,.msg_iovlen=1};
 if(count){
  msg.msg_control=control.bytes;msg.msg_controllen=CMSG_SPACE(count*sizeof(int));struct cmsghdr *c=CMSG_FIRSTHDR(&msg);assert(c);
  c->cmsg_level=SOL_SOCKET;c->cmsg_type=SCM_RIGHTS;c->cmsg_len=CMSG_LEN(count*sizeof(int));
  for(unsigned i=0;i<count;i++)memcpy(CMSG_DATA(c)+i*sizeof(int),&file,sizeof(int));
 }
 assert(sendmsg(fd,&msg,MSG_NOSIGNAL)==1);
}
int main(void){
 alarm(10);_Static_assert(sizeof(struct native_handle_wire)==64,"wire size");
 unsigned baseline=fds();assert(cpu_stream_parent()==ENAMETOOLONG);
 struct cpu_stream s={.fd=-1,.pending=-1};assert(cpu_stream_start(&s,NULL)==ENOTSUP);
 FILE *file=tmpfile(),*other=tmpfile();assert(file&&other);
 int fd=fileno(file);assert(!ftruncate(fd,4096)&&!ftruncate(fileno(other),4096));
 struct native_handle_wire good={.version=12,.fds=1,.ints=8,.data={fd,0x03141592,0,4096,0}};
 int pair[2];assert(!socketpair(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0,pair));unsigned open=fds();
 for(int round=0;round<32;round++)for(int test=0;test<12;test++){
  struct native_handle_wire copy=good,received;int source=fd;unsigned count=1;
  switch(test){
   case 0:copy.version=9;break;case 1:copy.fds=0;break;case 2:copy.ints=7;break;
   case 3:copy.data[1]=0;break;case 4:copy.data[3]=4097;break;case 5:copy.data[4]=4096;break;
   case 6:copy.data[4]=-1;break;case 7:copy.data[11]=1;break;case 8:source=pair[0];break;
   case 9:count=0;break;case 10:count=2;break;case 11:count=8;break;
  }
  send_handle(pair[0],&copy,source,count);assert(cpu_stream_read_handle(pair[1],&received)<0);assert(fds()==open);
 }
 s.fd=pair[1];assert(!pthread_mutex_init(&s.lock,NULL));assert(!pthread_create(&s.thread,NULL,cpu_stream_reader,&s));
 for(int test=0;test<65;test++){
  send_handle(pair[0],&good,fd,1);char ack[3];assert(recv(pair[0],ack,3,MSG_WAITALL)==3&&!memcmp(ack,"ACK",3));
  if(test==64)break; /* pending ownership must be retired on close */
  struct native_handle_wire target=good;
  if(test==1)target.data[0]=fileno(other);
  if(test==2)target.data[4]=4;
  int taken=cpu_stream_take(&s,&target);
  if(test==1||test==2)assert(taken==-1);
  else {assert(taken>=0&&taken!=fd&&(fcntl(taken,F_GETFD)&FD_CLOEXEC));close(taken);}
  assert(cpu_stream_take(&s,&good)==-1&&fds()==open);
 }
 cpu_stream_stop(&s);cpu_stream_stop(&s);close(pair[0]);assert(!fclose(file)&&!fclose(other));
 assert(fds()==baseline);alarm(0);
 puts("COMPOSER_CPU_STREAM_UNIT_OK invalid=384 handoffs=65 wrong_inode_and_offset_denied=yes reader_joined=yes fd_baseline_restored=yes");return 0;
}
