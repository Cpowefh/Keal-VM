/* Real managed filesystem + production stale-temporary selector. No guest/App boot. */
#define _GNU_SOURCE 1
#include "../host-app/src/main/cpp/guest_property_service.c"
#include <assert.h>
static void put(int dir,const char *name){int fd=openat(dir,name,O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600);assert(fd>=0);assert(write(fd,"keep-or-remove",14)==14);assert(!close(fd));}
int main(int argc,char **argv){
 assert(argc==2);char root[PATH_MAX];assert(snprintf(root,sizeof(root),"%s/property-prefix-XXXXXX",argv[1])<(int)sizeof(root));assert(mkdtemp(root));
 int top=open(root,O_RDONLY|O_DIRECTORY|O_CLOEXEC);assert(top>=0);assert(!mkdirat(top,"data",0700));int data=openat(top,"data",O_RDONLY|O_DIRECTORY|O_CLOEXEC);assert(data>=0);assert(!mkdirat(data,"property",0700));int prop=openat(data,"property",O_RDONLY|O_DIRECTORY|O_CLOEXEC);assert(prop>=0);
 const char *stale=".keal_vm-properties-1234-abcdef0123456789.tmp";
 const char *unknown=".unknown-properties-1234-abcdef0123456789.tmp";
 const char *suffix=".keal_vm-properties-1234-abcdef0123456789.keep";
 const char *link=".keal_vm-properties-1234-link.tmp";
 put(prop,stale);put(prop,unknown);put(prop,suffix);put(top,"external");assert(!symlinkat("../../external",prop,link));
 assert(!persist_open(root));struct stat st;
 assert(fstatat(prop,stale,&st,AT_SYMLINK_NOFOLLOW)==-1&&errno==ENOENT);
 assert(!fstatat(prop,unknown,&st,AT_SYMLINK_NOFOLLOW)&&S_ISREG(st.st_mode));
 assert(!fstatat(prop,suffix,&st,AT_SYMLINK_NOFOLLOW)&&S_ISREG(st.st_mode));
 assert(!fstatat(prop,link,&st,AT_SYMLINK_NOFOLLOW)&&S_ISLNK(st.st_mode));
 assert(!fstatat(top,"external",&st,AT_SYMLINK_NOFOLLOW)&&st.st_size==14);
 assert(!close(persistence_lock));persistence_lock=-1;assert(!close(persistence_dir));persistence_dir=-1;
 assert(!unlinkat(prop,unknown,0));assert(!unlinkat(prop,suffix,0));assert(!unlinkat(prop,link,0));assert(!unlinkat(prop,"keal_vm-properties.lock",0));assert(!close(prop));assert(!unlinkat(data,"property",AT_REMOVEDIR));assert(!close(data));assert(!unlinkat(top,"data",AT_REMOVEDIR));assert(!unlinkat(top,"external",0));assert(!close(top));assert(!rmdir(root));
 puts("PROPERTY_RENAMED_TEMP_PREFIX_OK stale_owned_regular_removed unknown_suffix_symlink_and_external_preserved=yes");return 0;
}
