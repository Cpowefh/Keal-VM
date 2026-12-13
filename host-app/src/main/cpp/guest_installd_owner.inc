/* Cooperative single-UID profile requested by the user. Not kernel chown,
 * multi-UID isolation or a sandbox. Applies ONLY to role=installd and an
 * existing app-owned regular inode/directory below permitted guest data paths.
 * Every path component is opened nofollow; all other failures stay failures.
 * No original ELF patch, UID spoof, host Binder, SELinux/capability success. */
extern int keal_vm_installd_owner_permitted(int,uint32_t,uint32_t,uint32_t,uint32_t,const unsigned char*,size_t);
static int installd_owner_role(void){const char *role=boot_env("KEAL_VM_BOOT_ROLE");return role&&!strcmp(role,"installd");}
static int installd_owner_fd(const char *physical){
 const char *root=boot_env("KEAL_VM_GUEST_ROOT");
 if(!root||!physical||!prefix(physical,root)||!strcmp(physical,root)){errno=EXDEV;return -1;}
 const char *tail=physical+strlen(root);
 if(!keal_vm_installd_owner_permitted(1,getuid(),getuid(),1000,9997,(const unsigned char*)tail,strlen(tail))){errno=EXDEV;return -1;}
 int fd=(int)syscall(SYS_openat,AT_FDCWD,root,O_PATH|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC,0);if(fd<0)return -1;
 struct stat st;if(fstat(fd,&st)||st.st_uid!=getuid()){int e=errno?errno:EACCES;syscall(SYS_close,fd);errno=e;return -1;}
 const char *part=tail+1;
 while(*part){const char *end=strchr(part,'/');size_t size=end?(size_t)(end-part):strlen(part);char component[NAME_MAX+1];
  if(!size||size>NAME_MAX){syscall(SYS_close,fd);errno=EINVAL;return -1;}
  memcpy(component,part,size);component[size]=0;
  int next=(int)syscall(SYS_openat,fd,component,O_PATH|O_NOFOLLOW|O_CLOEXEC|(end?O_DIRECTORY:0),0);
  int e=errno;syscall(SYS_close,fd);if(next<0){errno=e;return -1;}fd=next;
  if(fstat(fd,&st)||(!S_ISDIR(st.st_mode)&&!S_ISREG(st.st_mode))||st.st_uid!=getuid()){
   e=errno?errno:EACCES;syscall(SYS_close,fd);errno=e;return -1;
  }
  if(!end)break;part=end+1;
 }
 return fd;
}
static int installd_owner_adapt_fd(int fd,uid_t uid,gid_t gid,int real_error){
 if(real_error!=EPERM||!installd_owner_role())return 0;
 char proc[64],physical[PATH_MAX];snprintf(proc,sizeof(proc),"/proc/self/fd/%d",fd);
 long n=syscall(SYS_readlinkat,AT_FDCWD,proc,physical,sizeof(physical)-1);if(n<=0||n>=(long)sizeof(physical)-1)return 0;physical[n]=0;
 const char *root=boot_env("KEAL_VM_GUEST_ROOT");if(!root||!prefix(physical,root)||!strcmp(physical,root))return 0;
 const char *tail=physical+strlen(root);struct stat a,b;
 if(fstat(fd,&a)||(!S_ISDIR(a.st_mode)&&!S_ISREG(a.st_mode))||!keal_vm_installd_owner_permitted(1,getuid(),a.st_uid,uid,gid,(const unsigned char*)tail,strlen(tail)))return 0;
 int checked=installd_owner_fd(physical);if(checked<0)return 0;
 int same=!fstat(checked,&b)&&a.st_dev==b.st_dev&&a.st_ino==b.st_ino;syscall(SYS_close,checked);if(!same)return 0;
 static _Atomic unsigned count;unsigned observed=atomic_fetch_add(&count,1)+1;
 if(observed<=32||observed%128==0){fprintf(stderr,"GUEST_INSTALLD_LOGICAL_OWNER_ADAPTED path=%s requested_uid=%u requested_gid=%u real_uid=%u real_gid=%u kernel_chown_errno=%d physical_owner_unchanged=yes single_UID_profile=yes multi_UID_isolation=no count=%u\n",tail,uid,gid,a.st_uid,a.st_gid,real_error,observed);fflush(stderr);}
 return 1;
}
