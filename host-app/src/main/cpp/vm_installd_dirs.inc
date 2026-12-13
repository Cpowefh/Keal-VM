/* Host init responsibility only: create actual app-owned private parents.
 * Never write layout_version, invent inode/UID metadata, or follow symlinks. */
static int prepare_installd_parents(const char *root){
 const char *paths[]={"data/misc/user/0","data/misc/installd","data/app","data/user/0","data/user_de/0",NULL};
 for(unsigned i=0;paths[i];i++){
  int fd=open(root,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);if(fd<0)return -1;
  const char *at=paths[i];int error=0;
  while(*at){const char *slash=strchr(at,'/');size_t n=slash?(size_t)(slash-at):strlen(at);char name[NAME_MAX+1];
   if(n==0||n>NAME_MAX){error=EINVAL;break;}memcpy(name,at,n);name[n]=0;
   if(mkdirat(fd,name,0700)&&errno!=EEXIST){error=errno;break;}
   int next=openat(fd,name,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);if(next<0){error=errno;break;}
   struct stat st;if(fstat(next,&st)||st.st_uid!=getuid()){error=EACCES;close(next);break;}
   close(fd);fd=next;if(!slash)break;at=slash+1;
  }
  close(fd);if(error){errno=error;return -1;}
 }
 return 0;
}
