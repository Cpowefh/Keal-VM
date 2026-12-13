/* Real Unix pathname IPC through guest root; abstract addresses stay exact.
 * Checks malformed lengths and long mapped paths fail rather than hit host. */
#define _GNU_SOURCE 1
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
static socklen_t address(struct sockaddr_un *out,const char *name){memset(out,0,sizeof(*out));out->sun_family=AF_UNIX;assert(strlen(name)<sizeof(out->sun_path));strcpy(out->sun_path,name);return offsetof(struct sockaddr_un,sun_path)+strlen(name)+1;}
static int fresh(int type){int fd=socket(AF_UNIX,type|SOCK_CLOEXEC,0);assert(fd>=0);return fd;}
int main(void){
 const char *root=getenv("KEAL_VM_GUEST_ROOT");assert(root);char path[108],physical[4096];
 snprintf(path,sizeof(path),"/ipc/vm-socket-%d",getpid());assert(mkdir("/ipc",0700)==0||errno==EEXIST);
 struct sockaddr_un addr;socklen_t length=address(&addr,path);int server=fresh(SOCK_STREAM),client=fresh(SOCK_STREAM);assert(bind(server,(struct sockaddr*)&addr,length)==0);assert(listen(server,1)==0);
 snprintf(physical,sizeof(physical),"%s%s",root,path);struct stat st;assert(stat(path,&st)==0&&S_ISSOCK(st.st_mode));struct stat actual;assert(fstatat(AT_FDCWD,physical,&actual,AT_SYMLINK_NOFOLLOW)==0&&actual.st_ino==st.st_ino);
 assert(connect(client,(struct sockaddr*)&addr,length)==0);int accepted=accept4(server,NULL,NULL,SOCK_CLOEXEC);assert(accepted>=0);assert(write(client,"IPC",3)==3);char bytes[8]={0};assert(read(accepted,bytes,3)==3&&!strcmp(bytes,"IPC"));close(accepted);close(client);close(server);assert(unlink(path)==0);
 length=address(&addr,path);server=fresh(SOCK_DGRAM);client=fresh(SOCK_DGRAM);assert(bind(server,(struct sockaddr*)&addr,length)==0);
 assert(sendto(client,"to",2,0,(struct sockaddr*)&addr,length)==2);assert(recv(server,bytes,2,0)==2&&!memcmp(bytes,"to",2));
 struct iovec iov={.iov_base="msg",.iov_len=3};struct msghdr message={.msg_name=&addr,.msg_namelen=length,.msg_iov=&iov,.msg_iovlen=1};assert(sendmsg(client,&message,0)==3);assert(recv(server,bytes,3,0)==3&&!memcmp(bytes,"msg",3));close(server);close(client);assert(unlink(path)==0);
 /* Abstract address includes embedded NUL after prefix; changing addrlen or
  * treating it as a C string would silently change the kernel endpoint. */
 memset(&addr,0,sizeof(addr));addr.sun_family=AF_UNIX;int n=snprintf(addr.sun_path+1,sizeof(addr.sun_path)-1,"vm.abs.%d",getpid());addr.sun_path[n+2]='Q';length=offsetof(struct sockaddr_un,sun_path)+n+3;
 server=fresh(SOCK_DGRAM);client=fresh(SOCK_DGRAM);assert(bind(server,(struct sockaddr*)&addr,length)==0);assert(sendto(client,"abs",3,0,(struct sockaddr*)&addr,length)==3);assert(recv(server,bytes,3,0)==3&&!memcmp(bytes,"abs",3));close(server);close(client);
 server=fresh(SOCK_DGRAM);address(&addr,"/ipc/oversize");errno=0;assert(bind(server,(struct sockaddr*)&addr,sizeof(addr)+1)==-1&&errno==EINVAL);
 memset(addr.sun_path,'x',sizeof(addr.sun_path));memcpy(addr.sun_path,"/ipc/",5);errno=0;assert(bind(server,(struct sockaddr*)&addr,sizeof(addr))==-1&&errno==ENAMETOOLONG);
 length=address(&addr,"/ipc/../sys/power/socket-test");errno=0;assert(bind(server,(struct sockaddr*)&addr,length)==-1&&errno==EACCES);
 close(server);puts("GUEST_UNIX_SOCKET_MAPPING_OK stream=real datagram=sendto+sendmsg inode=private abstract=byte-exact oversized=EINVAL long=ENAMETOOLONG power=EACCES no-fake-IPC=yes");return 0;
}
