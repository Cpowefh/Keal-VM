/* Host init responsibility only: create real app-owned private directories the
 * original binaries expect to exist inside the guest tree.
 *
 * The pinned original EventHub constructor registers inotify watches on the
 * literal paths /dev and /dev/input and asserts (LOG_ALWAYS_FATAL) if either
 * watch fails. /dev exists in the unpacked guest tree; /dev/input must exist as
 * a real directory or the original input reader cannot start.
 *
 * No device node, character device, sysfs entry or kernel object is created or
 * imitated. With no input hardware the guest legitimately has no input devices,
 * which is what an empty directory represents. No chown, no layout forgery. */
static int prepare_guest_device_dirs(const char *root){
 const char *paths[]={"dev","dev/input",NULL};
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
