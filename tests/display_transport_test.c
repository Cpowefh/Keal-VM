/* Production receiver code, real socket/SCM_RIGHTS/file mappings, headless sink.
 * Tests only transport/ownership/lifecycle, explicitly NOT an Android Surface. */
#define _GNU_SOURCE 1
#define KEAL_VM_HEADLESS_DISPLAY_TEST 1
#include <assert.h>
#include <dirent.h>
#include <limits.h>
#include "../host-app/src/main/cpp/vm_display.c"
static unsigned fd_count(void){DIR *d=opendir("/proc/self/fd");assert(d);unsigned n=0;struct dirent *e;while((e=readdir(d)))if(strcmp(e->d_name,".")&&strcmp(e->d_name,".."))n++;closedir(d);return n;}
static int connect_sink(const char *name){int fd=socket(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0);assert(fd>=0);struct sockaddr_un a={.sun_family=AF_UNIX};memcpy(a.sun_path+1,name,strlen(name));assert(!connect(fd,(struct sockaddr*)&a,offsetof(struct sockaddr_un,sun_path)+1+strlen(name)));struct timeval timeout={.tv_sec=3};assert(!setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout)));return fd;}
static int deliver(int fd,struct vm_display_frame *f,const int *fds,unsigned count,int short_packet){
 struct iovec iov={f,short_packet?79:sizeof(*f)};union {struct cmsghdr align;unsigned char bytes[CMSG_SPACE(2*sizeof(int))];} control={0};struct msghdr m={.msg_iov=&iov,.msg_iovlen=1};
 if(count){m.msg_control=control.bytes;m.msg_controllen=CMSG_SPACE(count*sizeof(int));struct cmsghdr *c=CMSG_FIRSTHDR(&m);c->cmsg_level=SOL_SOCKET;c->cmsg_type=SCM_RIGHTS;c->cmsg_len=CMSG_LEN(count*sizeof(int));memcpy(CMSG_DATA(c),fds,count*sizeof(int));}
 assert(sendmsg(fd,&m,MSG_NOSIGNAL)==(ssize_t)iov.iov_len);int32_t ack=-1;assert(recv(fd,&ack,sizeof(ack),0)==sizeof(ack));return ack;
}
int main(int argc,char **argv){
 assert(argc==2);char dir[PATH_MAX];snprintf(dir,sizeof(dir),"%s/display-test-XXXXXX",argv[1]);assert(mkdtemp(dir));
 unsigned baseline=fd_count();char name[80];snprintf(name,sizeof(name),"keal_vm.display.test.%d",getpid());const char *token="1234567890abcdef1234567890abcdef";
 assert(!vm_display_start(name,token,dir));assert(vm_display_start(name,token,dir)==-1&&errno==EBUSY);
 char path[PATH_MAX];snprintf(path,sizeof(path),"%s/real-pixel-backing",dir);int backing=open(path,O_RDWR|O_CREAT|O_EXCL|O_CLOEXEC,0600);assert(backing>=0);
 unsigned char pixels[48];for(unsigned i=0;i<sizeof(pixels);i++)pixels[i]=(unsigned char)(i+1);assert(write(backing,pixels,sizeof(pixels))==sizeof(pixels));
 struct vm_display_frame good={.magic=VM_DISPLAY_MAGIC,.version=1,.width=3,.height=2,.stride=4,.format=1,.sequence=1,.offset=4,.bytes=44};memcpy(good.token,token,32);
 int fd=connect_sink(name);assert(deliver(fd,&good,&backing,1,0)==0);
 pthread_mutex_lock(&display_lock);assert(received==1&&posted==0&&latest_width==3&&latest_height==2);assert(!memcmp(latest,pixels+4,12)&&!memcmp(latest+12,pixels+20,12));pthread_mutex_unlock(&display_lock);close(fd);
 for(unsigned test=0;test<11;test++){
  struct vm_display_frame f=good;fd=connect_sink(name);int passed[2]={backing,backing};unsigned count=1;int short_packet=0,pipefds[2]={-1,-1};
  switch(test){case 0:f.token[0]='X';break;case 1:f.width=0;break;case 2:f.width=4097;break;case 3:f.stride=2;break;case 4:f.bytes=7;break;case 5:f.offset=48;break;case 6:f.format=5;break;case 7:count=0;break;case 8:count=2;break;case 9:short_packet=1;break;case 10:assert(!pipe(pipefds));passed[0]=pipefds[0];break;}
  assert(deliver(fd,&f,passed,count,short_packet)!=0);close(fd);if(pipefds[0]>=0){close(pipefds[0]);close(pipefds[1]);}
 }
 close(backing);vm_display_stop();assert(!running&&listener==-1&&connection==-1);assert(fd_count()==baseline);
 char report[512];vm_display_report(report,sizeof(report));assert(received==1&&posted==0&&rejected==11);
 free(latest);latest=NULL;
 puts("DISPLAY_TRANSPORT_TEST_OK cases=13 actual_SCM_RIGHTS=yes padded_stride_offset_pixel_copy=yes wrong_token_and_malformed_FDs_rejected=yes FD_baseline_restored=yes stop_joined=yes host_Surface_posts=0 desktop_verified=no");
 return 0;
}
