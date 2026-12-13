#define _GNU_SOURCE 1
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
static unsigned checks;
#define CHECK(x) do{checks++;if(!(x)){fprintf(stderr,"CHECK_FAILED line=%d errno=%d\n",__LINE__,errno);abort();}}while(0)
static void actual(const char *p){struct stat s;CHECK(!lstat(p,&s));CHECK(s.st_uid==getuid()&&s.st_gid==getgid());}
int main(int argc,char **argv){
 CHECK(argc==2);int enabled=!strcmp(argv[1],"on");
 const char *root=getenv("KEAL_VM_GUEST_ROOT");CHECK(root);char path[4096],host[4096],alias[4096];
 snprintf(path,sizeof(path),"%s/data/app/owner-boundary",root);CHECK(!mkdir(path,0700)||errno==EEXIST);actual(path);
 int rc=chown(path,1000,9997);CHECK(enabled?rc==0:(rc==-1&&errno==EPERM));actual(path);
 rc=chown("/data/app/owner-boundary",1000,9997);CHECK(enabled?rc==0:(rc==-1&&errno==EPERM));actual(path);
 int fd=open(path,O_RDONLY|O_DIRECTORY|O_CLOEXEC);CHECK(fd>=0);
 rc=fchown(fd,1000,9997);CHECK(enabled?rc==0:(rc==-1&&errno==EPERM));actual(path);
 CHECK(chown(path,1001,9997)==-1&&errno==EPERM);CHECK(fchown(fd,1000,1000)==-1&&errno==EPERM);
 CHECK(fchown(-1,1000,9997)==-1&&errno==EBADF);
 CHECK(chown("/data/app/owner-boundary-missing",1000,9997)==-1&&errno==ENOENT);
 CHECK(fchownat(fd,"",1000,9997,0)==-1&&errno==ENOENT);
 CHECK(fchownat(fd,".",1000,9997,0)==-1&&errno==EPERM); /* explicit: relative path not adapted */
 snprintf(host,sizeof(host),"%s/outside-owner-boundary",getenv("KEAL_VM_BOOT_LOG_DIR"));CHECK(!mkdir(host,0700)||errno==EEXIST);
 CHECK(chown(host,1000,9997)==-1&&errno==EPERM);actual(host);
 snprintf(alias,sizeof(alias),"%s/data/app/owner-boundary-alias",root);unlink(alias);CHECK(!symlink(host,alias));
 CHECK(lchown(alias,1000,9997)==-1&&errno==EPERM);CHECK(chown(alias,1000,9997)==-1&&errno==EPERM);actual(host);
 int out=open(host,O_RDONLY|O_DIRECTORY|O_CLOEXEC);CHECK(out>=0);CHECK(fchown(out,1000,9997)==-1&&errno==EPERM);close(out);
 CHECK(!unlink(alias));CHECK(!symlink(path,alias));
 CHECK(chown(alias,1000,9997)==-1&&errno==EPERM);CHECK(lchown(alias,1000,9997)==-1&&errno==EPERM);CHECK(!unlink(alias));
 char regular[4096];snprintf(regular,sizeof(regular),"%s/regular",path);
 int file=open(regular,O_CREAT|O_EXCL|O_RDWR|O_CLOEXEC,0600);CHECK(file>=0);CHECK(write(file,"payload",7)==7);
 rc=lchown(regular,1000,9997);CHECK(enabled?rc==0:(rc==-1&&errno==EPERM));actual(regular);
 rc=fchown(file,1000,9997);CHECK(enabled?rc==0:(rc==-1&&errno==EPERM));actual(regular);
 char data[7];CHECK(lseek(file,0,SEEK_SET)==0&&read(file,data,7)==7&&!memcmp(data,"payload",7));
 CHECK(!unlink(regular));CHECK(fchown(file,1000,9997)==-1&&errno==EPERM);close(file);
 for(unsigned i=0;i<256;i++){rc=chown(path,1000,9997);CHECK(enabled?rc==0:(rc==-1&&errno==EPERM));}
 CHECK(!rmdir(host));close(fd);CHECK(!rmdir(path));
 printf("INSTALLD_OWNER_PRELOAD_BOUNDARY_OK checks=%u role=%s kernel_owner_unchanged=yes missing_wrong_tuple_relative_outside_symlink_denied=yes App_UID_acceptance=no\n",checks,argv[1]);
}
