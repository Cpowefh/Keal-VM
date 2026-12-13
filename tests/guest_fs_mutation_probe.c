/* Original guest libc + production shim mutation contract. Not an APK feature
 * test and not a sandbox claim. Verifies real on-disk mode/owner/inode/content. */
#define _GNU_SOURCE 1
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
int main(void){
 const char *root=getenv("KEAL_VM_GUEST_ROOT");assert(root&&*root);
 char directory[PATH_MAX],physical[PATH_MAX],one[PATH_MAX],two[PATH_MAX];
 snprintf(directory,sizeof(directory),"/data/local/tmp/keal_vm-mutation-%ld",(long)getpid());
 assert(snprintf(physical,sizeof(physical),"%s%s",root,directory)<(int)sizeof(physical));
 assert(mkdir(directory,0700)==0);errno=0;assert(mkdir(directory,0700)==-1&&errno==EEXIST);
 struct stat st;assert(stat(physical,&st)==0&&S_ISDIR(st.st_mode)&&st.st_uid==getuid());
 assert(chmod(directory,0750)==0);assert(stat(physical,&st)==0&&(st.st_mode&0777)==0750);
 int dir=open(directory,O_RDONLY|O_DIRECTORY|O_CLOEXEC);assert(dir>=0);
 assert(mkdirat(dir,"child",0700)==0);assert(unlinkat(dir,"child",AT_REMOVEDIR)==0);
 assert(snprintf(one,sizeof(one),"%s/one",directory)<(int)sizeof(one));
 assert(snprintf(two,sizeof(two),"%s/two",directory)<(int)sizeof(two));
 int fd=open(one,O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600);assert(fd>=0);
 assert(write(fd,"real-data",9)==9);assert(fstat(fd,&st)==0);ino_t inode=st.st_ino;assert(close(fd)==0);
 assert(chown(one,getuid(),getgid())==0);assert(lchown(one,getuid(),getgid())==0);
 assert(fchownat(dir,"one",getuid(),getgid(),0)==0);
 assert(chmod(one,0640)==0);assert(fchmodat(dir,"one",0600,0)==0);
 if(getuid()!=0){errno=0;assert(chown(one,0,(gid_t)-1)==-1&&(errno==EPERM||errno==EACCES));}
 assert(stat(one,&st)==0&&st.st_uid==getuid()&&st.st_ino==inode&&(st.st_mode&0777)==0600);
 assert(rename(one,two)==0);assert(renameat(dir,"two",dir,"one")==0);
 fd=open(one,O_RDONLY|O_CLOEXEC);assert(fd>=0);char data[10]={0};assert(read(fd,data,9)==9&&!strcmp(data,"real-data"));assert(close(fd)==0);
 errno=0;assert(rmdir(directory)==-1&&errno==ENOTEMPTY);
 assert(unlink(one)==0);errno=0;assert(unlink(one)==-1&&errno==ENOENT);
 assert(close(dir)==0);assert(rmdir(directory)==0);errno=0;assert(stat(physical,&st)==-1&&errno==ENOENT);
 errno=0;assert(chmod("/sys/power/state",0600)==-1&&errno==EACCES);
 puts("GUEST_FS_REAL_MUTATION_OK mkdir chmod chown rename unlink relative-at inode-content-preserved=yes foreign-uid=denied no-fake-owner=yes");return 0;
}
