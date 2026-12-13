#define _GNU_SOURCE 1
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/android/binder.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <unistd.h>
static void check_fionread(const char *path){
 int fd=open(path,O_RDONLY|O_CLOEXEC),available=-1;
 assert(fd>=0&&ioctl(fd,FIONREAD,&available)==0&&available==4);
 char byte;
 assert(read(fd,&byte,1)==1&&ioctl(fd,FIONREAD,&available)==0&&available==3);
 assert(!ioctl(fd,FIOCLEX));
 close(fd);
 int p[2],s[2];
 assert(!pipe(p)&&!socketpair(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0,s));
 assert(write(p[1],"pipe",4)==4&&write(s[1],"sock",4)==4);
 assert(!ioctl(p[0],FIONREAD,&available)&&available==4);
 assert(!ioctl(s[0],FIONREAD,&available)&&available==4);
 close(p[0]);close(p[1]);close(s[0]);close(s[1]);
 puts("PRIVATE_NATIVE_FIONREAD_FILE_PIPE_SOCKET_OK");
}
int main(int argc,char **argv){
 if(argc==3&&!strcmp(argv[1],"fionread")){
  check_fionread(argv[2]);
  return 0;
 }
 int fd=open("/dev/binder",O_RDWR|O_CLOEXEC);
 if(argc==2&&!strcmp(argv[1],"deny")){assert(fd<0&&errno==EACCES);puts("PRIVATE_AUTH_REJECTION_OK");return 0;}
 assert(fd>=0);
 struct binder_version version={0};assert(!ioctl(fd,BINDER_VERSION,&version)&&version.protocol_version==BINDER_CURRENT_PROTOCOL_VERSION);
 uint32_t threads=4;assert(!ioctl(fd,BINDER_SET_MAX_THREADS,&threads));
 void *map=mmap(NULL,1024*1024,PROT_READ,MAP_PRIVATE,fd,0);assert(map!=MAP_FAILED);
 unsigned char output[4+sizeof(struct binder_transaction_data)],input[4096];uint32_t cmd=BC_TRANSACTION;
 memcpy(output,&cmd,4);struct binder_transaction_data tx={0};tx.code=0x5f504e47u;memcpy(output+4,&tx,sizeof(tx));
 struct binder_write_read b={0};b.write_size=sizeof(output);b.write_buffer=(binder_uintptr_t)(uintptr_t)output;b.read_size=sizeof(input);b.read_buffer=(binder_uintptr_t)(uintptr_t)input;
 assert(!ioctl(fd,BINDER_WRITE_READ,&b)&&b.write_consumed==sizeof(output));memcpy(&cmd,input,4);assert(cmd==BR_TRANSACTION_COMPLETE);
 memset(&b,0,sizeof(b));b.read_size=4;b.read_buffer=(binder_uintptr_t)(uintptr_t)input;
 assert(ioctl(fd,BINDER_WRITE_READ,&b)==-1&&errno==ENOSPC&&b.read_consumed==0);
 b.read_size=sizeof(input);assert(!ioctl(fd,BINDER_WRITE_READ,&b));memcpy(&cmd,input,4);assert(cmd==BR_REPLY);
 struct binder_transaction_data reply;memcpy(&reply,input+4,sizeof(reply));assert(reply.flags&TF_STATUS_CODE);assert(reply.data_size==4);int status=-1;memcpy(&status,(void*)(uintptr_t)reply.data.ptr.buffer,4);assert(status==0);
 unsigned char release[4+sizeof(binder_uintptr_t)];cmd=BC_FREE_BUFFER;memcpy(release,&cmd,4);memcpy(release+4,&reply.data.ptr.buffer,sizeof(binder_uintptr_t));
 memset(&b,0,sizeof(b));b.write_size=sizeof(release);b.write_buffer=(binder_uintptr_t)(uintptr_t)release;assert(!ioctl(fd,BINDER_WRITE_READ,&b));
 uint32_t one=1;assert(ioctl(fd,BINDER_ENABLE_ONEWAY_SPAM_DETECTION,&one)==-1&&errno==ENOTSUP);
 int old_flags=fcntl(fd,F_GETFL);assert(old_flags>=0&&fcntl(fd,F_SETFL,old_flags|O_NONBLOCK)==0);
 for(int i=0;i<3;i++){memset(&b,0,sizeof(b));b.read_size=sizeof(input);b.read_buffer=(binder_uintptr_t)(uintptr_t)input;errno=0;assert(ioctl(fd,BINDER_WRITE_READ,&b)==-1&&errno==EAGAIN&&b.read_consumed==0);}
 assert(fcntl(fd,F_SETFL,old_flags)==0);puts("PRIVATE_NATIVE_NONBLOCK_DRIVER_READ_EAGAIN_OK repeated_empty_reads_return_without_hang=yes");
 munmap(map,1024*1024);close(fd);puts("PRIVATE_NATIVE_BINDER_OK real private context PING/reply, version, anonymous mapping and buffer free; unsupported ioctl explicitly fails");return 0;
}
