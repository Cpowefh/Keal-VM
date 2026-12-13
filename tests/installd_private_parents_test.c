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
#include "vm_installd_dirs.inc"
static unsigned checks;
#define CHECK(x) do{checks++;assert(x);}while(0)
int main(int argc,char **argv){
 CHECK(argc==2);char path[PATH_MAX],root[PATH_MAX],other[PATH_MAX];
 CHECK(snprintf(root,sizeof(root),"%s/parent-test-XXXXXX",argv[1])<(int)sizeof(root));CHECK(mkdtemp(root)!=NULL);
 CHECK(!prepare_installd_parents(root));
 const char *paths[]={"data/misc/user/0","data/misc/installd","data/app","data/user/0","data/user_de/0"};
 for(unsigned i=0;i<5;i++){snprintf(path,sizeof(path),"%s/%s",root,paths[i]);struct stat st;CHECK(!lstat(path,&st));CHECK(S_ISDIR(st.st_mode)&&st.st_uid==getuid()&&(st.st_mode&0777)==0700);}
 snprintf(path,sizeof(path),"%s/data/misc/installd/layout_version",root);CHECK(access(path,F_OK)==-1&&errno==ENOENT);
 snprintf(path,sizeof(path),"%s/data/app/sentinel",root);int fd=open(path,O_CREAT|O_EXCL|O_WRONLY,0600);CHECK(fd>=0);CHECK(write(fd,"keep",4)==4);close(fd);
 snprintf(path,sizeof(path),"%s/data/app",root);CHECK(!chmod(path,0750));CHECK(!prepare_installd_parents(root));struct stat st;CHECK(!lstat(path,&st)&&(st.st_mode&0777)==0750);
 snprintf(path,sizeof(path),"%s/data/app/sentinel",root);fd=open(path,O_RDONLY);CHECK(fd>=0);char bytes[4];CHECK(read(fd,bytes,4)==4&&!memcmp(bytes,"keep",4));close(fd);
 CHECK(snprintf(other,sizeof(other),"%s/parent-outside-XXXXXX",argv[1])<(int)sizeof(other));CHECK(mkdtemp(other)!=NULL);
 snprintf(path,sizeof(path),"%s/data/user_de/0",root);CHECK(!rmdir(path));CHECK(!symlink(other,path));CHECK(prepare_installd_parents(root)==-1);CHECK(!unlink(path));CHECK(!mkdir(path,0700));
 snprintf(path,sizeof(path),"%s/data/user_de/0",root);CHECK(!rmdir(path));fd=open(path,O_CREAT|O_EXCL|O_WRONLY,0600);CHECK(fd>=0);close(fd);CHECK(prepare_installd_parents(root)==-1);CHECK(!unlink(path));
 printf("INSTALLD_PRIVATE_PARENTS_OK checks=%u actual_owner_and_new_mode=yes existing_data_mode_preserved=yes symlink_regular_rejected=yes layout_version_not_forged=yes\n",checks);
 /* Unique fixtures are retained for post-test inspection; no broad cleanup. */
}
