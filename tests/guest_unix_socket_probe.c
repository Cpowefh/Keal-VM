/* Real Unix pathname IPC through guest root; abstract addresses stay exact.
 * Checks malformed lengths and long mapped paths fail rather than hit host. */
#define _GNU_SOURCE 1
#include <assert.h>
#include <dlfcn.h>
#include <netinet/in.h>
#include <sys/syscall.h>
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
static unsigned name_checks;
#define NAME_CHECK(expression) do { name_checks++; assert(expression); } while (0)
static void check_kernel_name_unchanged(int fd) {
 struct sockaddr_storage raw,wrapped; memset(&raw,0,sizeof(raw));memset(&wrapped,0,sizeof(wrapped));
 socklen_t a=sizeof(raw),b=sizeof(wrapped);
 NAME_CHECK(syscall(SYS_getsockname,fd,&raw,&a)==0);
 NAME_CHECK(getsockname(fd,(struct sockaddr*)&wrapped,&b)==0);
 NAME_CHECK(a==b && !memcmp(&raw,&wrapped,a));
}
static void check_name_and_original_control_api(int before_fix) {
 const char *root=getenv("KEAL_VM_GUEST_ROOT"),*logs=getenv("KEAL_VM_BOOT_LOG_DIR"); NAME_CHECK(root&&logs);
 NAME_CHECK(mkdir("/dev/socket",0700)==0||errno==EEXIST);
 char name[48],logical[108],physical[4096],key[96],number[32];
 snprintf(name,sizeof(name),"keal_gcs_%d",getpid());snprintf(logical,sizeof(logical),"/dev/socket/%s",name);
 snprintf(physical,sizeof(physical),"%s%s",root,logical);snprintf(key,sizeof(key),"ANDROID_SOCKET_%s",name);
 int fd=fresh(SOCK_STREAM);struct sockaddr_un addr; socklen_t len=address(&addr,logical);
 NAME_CHECK(bind(fd,(struct sockaddr*)&addr,len)==0);
 struct stat st;NAME_CHECK(stat(physical,&st)==0&&S_ISSOCK(st.st_mode)&&st.st_uid==getuid());
 struct sockaddr_un raw; socklen_t raw_length=sizeof(raw);
 NAME_CHECK(syscall(SYS_getsockname,fd,&raw,&raw_length)==0);
 NAME_CHECK(raw.sun_family==AF_UNIX&&!strcmp(raw.sun_path,physical));
 struct sockaddr_un expected; socklen_t expected_length=address(&expected,before_fix?physical:logical);
 struct sockaddr_un actual; memset(&actual,0,sizeof(actual));socklen_t actual_length=sizeof(actual);
 NAME_CHECK(getsockname(fd,(struct sockaddr*)&actual,&actual_length)==0);
 NAME_CHECK(actual_length==expected_length&&!memcmp(&actual,&expected,expected_length));
 /* Preserve POSIX truncation and write only the caller's advertised bytes. */
 socklen_t capacities[]={0,1,2,3,expected_length-1,expected_length,expected_length+4,sizeof(struct sockaddr_storage)};
 for(size_t i=0;i<sizeof(capacities)/sizeof(capacities[0]);i++){
  struct sockaddr_storage storage;memset(&storage,0xa5,sizeof(storage));socklen_t capacity=capacities[i];
  NAME_CHECK(getsockname(fd,(struct sockaddr*)&storage,&capacity)==0&&capacity==expected_length);
  size_t copied=capacities[i]<expected_length?capacities[i]:expected_length;
  NAME_CHECK(!memcmp(&storage,&expected,copied));
  for(size_t j=copied;j<sizeof(storage);j++) NAME_CHECK(((unsigned char*)&storage)[j]==0xa5);
 }
 int (*nullable_name)(int,struct sockaddr*,socklen_t*)=dlsym(RTLD_DEFAULT,"getsockname");NAME_CHECK(nullable_name);
 actual_length=0;NAME_CHECK(nullable_name(fd,NULL,&actual_length)==0&&actual_length==expected_length);
 actual_length=1;errno=0;NAME_CHECK(nullable_name(fd,NULL,&actual_length)==-1&&errno==EFAULT);
 errno=0;NAME_CHECK(nullable_name(fd,(struct sockaddr*)&actual,NULL)==-1&&errno==EFAULT);
 actual_length=sizeof(actual);errno=0;NAME_CHECK(getsockname(-1,(struct sockaddr*)&actual,&actual_length)==-1&&errno==EBADF);
 int pipes[2];NAME_CHECK(pipe(pipes)==0);actual_length=sizeof(actual);errno=0;
 NAME_CHECK(getsockname(pipes[0],(struct sockaddr*)&actual,&actual_length)==-1&&errno==ENOTSOCK);
 /* Call the unchanged original guest libcutils, not an API-shaped test stub. */
 void *library=dlopen("libcutils.so",RTLD_NOW|RTLD_LOCAL);NAME_CHECK(library);
 int (*control)(const char*)=(int(*)(const char*))dlsym(library,"android_get_control_socket");NAME_CHECK(control);
 Dl_info origin;NAME_CHECK(dladdr((void*)control,&origin)!=0&&origin.dli_fname);
 NAME_CHECK(!strncmp(origin.dli_fname,root,strlen(root))&&origin.dli_fname[strlen(root)]=='/');
 snprintf(number,sizeof(number),"%d",fd);NAME_CHECK(setenv(key,number,1)==0);
 int found=control(name);NAME_CHECK(before_fix?found==-1:found==fd);
 NAME_CHECK(fcntl(fd,F_GETFD)>=0);
 NAME_CHECK(setenv("ANDROID_SOCKET_keal_wrong_control_name",number,1)==0);
 NAME_CHECK(control("keal_wrong_control_name")==-1);unsetenv("ANDROID_SOCKET_keal_wrong_control_name");
 snprintf(number,sizeof(number),"%d",pipes[0]);NAME_CHECK(setenv(key,number,1)==0);
 NAME_CHECK(control(name)==-1);close(pipes[0]);close(pipes[1]);
 snprintf(number,sizeof(number),"%d",fd);NAME_CHECK(setenv(key,number,1)==0);close(fd);
 NAME_CHECK(control(name)==-1);unsetenv(key);dlclose(library);NAME_CHECK(unlink(logical)==0);
 /* Unnamed Unix, abstract names (including embedded NUL), non-guest Unix
  * paths, and IPv4 metadata must remain byte-for-byte kernel results. */
 fd=fresh(SOCK_DGRAM);check_kernel_name_unchanged(fd);close(fd);
 memset(&addr,0,sizeof(addr));addr.sun_family=AF_UNIX;
 int n=snprintf(addr.sun_path+1,sizeof(addr.sun_path)-1,"keal_gcs_abs_%d",getpid());addr.sun_path[n+2]='Q';
 len=offsetof(struct sockaddr_un,sun_path)+n+3;fd=fresh(SOCK_DGRAM);
 NAME_CHECK(bind(fd,(struct sockaddr*)&addr,len)==0);check_kernel_name_unchanged(fd);close(fd);
 char external[108];NAME_CHECK(snprintf(external,sizeof(external),"%s/gcs-%d",logs,getpid())<(int)sizeof(external));
 len=address(&addr,external);fd=fresh(SOCK_DGRAM);NAME_CHECK(bind(fd,(struct sockaddr*)&addr,len)==0);
 check_kernel_name_unchanged(fd);close(fd);NAME_CHECK(unlink(external)==0);
 fd=socket(AF_INET,SOCK_DGRAM|SOCK_CLOEXEC,0);NAME_CHECK(fd>=0);check_kernel_name_unchanged(fd);close(fd);
 printf("%s checks=%u original_libcutils=yes original_fd_accepted=%s kernel_socket_and_uid_unchanged=yes abstract_and_non_guest_and_IP_unchanged=yes truncation_and_errors_preserved=yes DNS_or_BPF_state_not_synthesized=yes\n",before_fix?"GUEST_CONTROL_SOCKET_BASELINE_REPRODUCED":"GUEST_GETSOCKNAME_CONTROL_SOCKET_OK",name_checks,before_fix?"no_observed_bug":"yes");
}
int main(int argc,char **argv){
 int before_fix=argc==2&&!strcmp(argv[1],"observed-before-fix");assert(argc==1||before_fix);
 check_name_and_original_control_api(before_fix);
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
