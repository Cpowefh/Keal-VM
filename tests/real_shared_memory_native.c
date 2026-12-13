/* Keal-VM ashmem API and ioctl compatibility under the guest linker. */
#define _GNU_SOURCE 1
#include <assert.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/ashmem.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/system_properties.h>
#include <sys/wait.h>
#include <unistd.h>
static int transfer(int socket,int fd){char byte='F';struct iovec v={&byte,1};char control[CMSG_SPACE(sizeof(int))]={0};struct msghdr m={0};m.msg_iov=&v;m.msg_iovlen=1;m.msg_control=control;m.msg_controllen=sizeof(control);struct cmsghdr *c=CMSG_FIRSTHDR(&m);c->cmsg_level=SOL_SOCKET;c->cmsg_type=SCM_RIGHTS;c->cmsg_len=CMSG_LEN(sizeof(int));memcpy(CMSG_DATA(c),&fd,sizeof(fd));return sendmsg(socket,&m,MSG_NOSIGNAL)==1?0:-1;}
static int receive(int socket){char byte;struct iovec v={&byte,1};char control[CMSG_SPACE(sizeof(int))]={0};struct msghdr m={0};m.msg_iov=&v;m.msg_iovlen=1;m.msg_control=control;m.msg_controllen=sizeof(control);assert(recvmsg(socket,&m,MSG_CMSG_CLOEXEC)==1&&!(m.msg_flags&(MSG_TRUNC|MSG_CTRUNC)));struct cmsghdr *c=CMSG_FIRSTHDR(&m);assert(c&&c->cmsg_level==SOL_SOCKET&&c->cmsg_type==SCM_RIGHTS&&c->cmsg_len==CMSG_LEN(sizeof(int)));int fd;memcpy(&fd,CMSG_DATA(c),sizeof(fd));return fd;}
static void assert_denied(int fd,int protection){errno=0;void *m=mmap(NULL,4096,protection,MAP_SHARED,fd,0);assert(m==MAP_FAILED&&(errno==EPERM||errno==EACCES));}
static int mapping_has_exec(const void *address){FILE *f=fopen("/proc/self/maps","r");assert(f);char line[4096];uintptr_t p=(uintptr_t)address;int result=0;while(fgets(line,sizeof(line),f)){unsigned long long lo,hi;char perms[5];if(sscanf(line,"%llx-%llx %4s",&lo,&hi,perms)==3&&p>=lo&&p<hi){result=strchr(perms,'x')!=NULL;break;}}fclose(f);return result;}
static void assert_exec_downgraded(int fd){void *m=mmap(NULL,4096,PROT_READ|PROT_EXEC,MAP_SHARED,fd,0);assert(m!=MAP_FAILED&&!mapping_has_exec(m));assert(!mprotect(m,4096,PROT_READ|PROT_EXEC)&&!mapping_has_exec(m));munmap(m,4096);}
int main(void){
 void *utils=dlopen("libcutils.so",RTLD_NOW);if(!utils){fprintf(stderr,"GUEST_LIBCUTILS_ERROR %s\n",dlerror());return 2;}
 int (*create)(const char*,size_t)=dlsym(RTLD_DEFAULT,"ashmem_create_region");int (*size)(int)=dlsym(RTLD_DEFAULT,"ashmem_get_size_region");int (*protect)(int,int)=dlsym(RTLD_DEFAULT,"ashmem_set_prot_region");int (*valid)(int)=dlsym(RTLD_DEFAULT,"ashmem_valid");assert(create&&size&&protect&&valid);
 int fd=create("keal_vm-file-memory",4096);if(fd<0){perror("GUEST_FILE_ASHMEM_CREATE_FAILED");return 3;}struct stat actual;assert(!fstat(fd,&actual)&&S_ISREG(actual.st_mode));assert(valid(fd)==1&&size(fd)==4096&&ioctl(fd,ASHMEM_GET_SIZE)==4096);assert(fcntl(fd,F_GETFD)&FD_CLOEXEC);
 uint32_t *rw=mmap(NULL,4096,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);assert(rw!=MAP_FAILED);*rw=0x1234abcdu;
 int pair[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,pair));pid_t pid=fork();assert(pid>=0);
 if(!pid){
  close(pair[0]);close(fd);assert(!munmap(rw,4096));int shared=receive(pair[1]);assert(shared>=0&&valid(shared)==1&&size(shared)==4096);
  const uint32_t *ro=mmap(NULL,4096,PROT_READ,MAP_SHARED,shared,0);assert(ro!=MAP_FAILED&&*ro==0x1234abcdu);assert_denied(shared,PROT_READ|PROT_WRITE);assert_exec_downgraded(shared);
  errno=0;assert(protect(shared,PROT_READ|PROT_WRITE)==-1);errno=0;assert(mprotect((void*)ro,4096,PROT_READ|PROT_WRITE)==-1);
  assert(send(pair[1],"R",1,MSG_NOSIGNAL)==1);char next;assert(recv(pair[1],&next,1,0)==1&&*ro==0x9876fedcu);
  printf("REAL_FILE_ASHMEM_SCM_RIGHTS_CHILD_OK pid=%u uid=%u\n",(unsigned)getpid(),(unsigned)getuid());fflush(stdout);close(shared);close(pair[1]);_exit(0);
 }
 close(pair[1]);assert(!protect(fd,PROT_READ));assert(ioctl(fd,ASHMEM_GET_PROT_MASK)==PROT_READ);assert_denied(fd,PROT_READ|PROT_WRITE);assert_exec_downgraded(fd);assert(!transfer(pair[0],fd));char reply;assert(recv(pair[0],&reply,1,0)==1&&reply=='R');
 // NDK contract: existing mappings are intentionally unaffected by restriction.
 *rw=0x9876fedcu;assert(send(pair[0],"N",1,MSG_NOSIGNAL)==1);int status;assert(waitpid(pid,&status,0)==pid&&WIFEXITED(status)&&WEXITSTATUS(status)==0);
 close(pair[0]);munmap(rw,4096);
 void *readonly=mmap(NULL,4096,PROT_READ,MAP_SHARED,fd,0);assert(readonly!=MAP_FAILED);
 assert(!protect(fd,PROT_NONE));
 assert(!mprotect(readonly,4096,PROT_NONE));
 errno=0;assert(mprotect(readonly,4096,PROT_READ)==-1&&errno==EACCES);
 assert_denied(fd,PROT_READ);
 assert(!munmap(readonly,4096));close(fd);
 void *anonymous=mmap(NULL,4096,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
 assert(anonymous!=MAP_FAILED&&!mprotect(anonymous,4096,PROT_READ|PROT_WRITE));
 *(volatile char*)anonymous='A';assert(!munmap(anonymous,4096));
 // libcutils intentionally treats an invalid ashmem descriptor as fatal.
 // Test the raw kernel failure instead of inventing a recoverable platform API.
 int other=open("/dev/null",O_RDONLY|O_CLOEXEC);assert(other>=0);errno=0;assert(ioctl(other,ASHMEM_GET_SIZE)==-1&&errno==ENOTTY);close(other);
 errno=0;assert(open("/dev/ashmem",O_RDWR|O_CREAT,0600)==-1&&errno==EINVAL);
 for(int i=0;i<100;i++){int temporary=create("keal_vm-real-memory-lifecycle",4096);assert(temporary>=0&&size(temporary)==4096);assert(!close(temporary));}
 puts("REAL_FILE_BACKEND_SHARED_DATA_RO_AND_EXEC_DOWNGRADE_OK");return 0;
}
