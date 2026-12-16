/* Original single-writer private property service. Original guest Bionic owns
 * trie/prop_info/dirty-backup/serial/futex semantics; this file supplies scoped
 * authorization and real durable persist.* commits, never fake success. */
#define _GNU_SOURCE 1
#include "guest_property_service.h"
#include "guest_property_store.h"
#include <ctype.h>
#include <dirent.h>
#include <sys/file.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
struct persistent {char key[GP_NAME_MAX+1];char value[GP_VALUE_MAX+1];};
struct persist_header {uint32_t magic,version,count,checksum;};
_Static_assert(sizeof(struct persistent)==348,"Private persistence schema");
static struct persistent saved[GP_PERSIST_MAX];static unsigned saved_count;
static int persistence_dir=-1,persistence_lock=-1,area_fd=-1,enabled,fatal_state;
static struct gp_area *shared_area;
static unsigned seeded;
static int write_all(int fd,const void *data,size_t size){const unsigned char *p=data;while(size){ssize_t n=write(fd,p,size);if(n<0&&errno==EINTR)continue;if(n<=0){if(!n)errno=EIO;return -1;}p+=n;size-=(size_t)n;}return 0;}
static int read_all(int fd,void *data,size_t size){unsigned char *p=data;while(size){ssize_t n=read(fd,p,size);if(n<0&&errno==EINTR)continue;if(n<=0){if(!n)errno=EIO;return -1;}p+=n;size-=(size_t)n;}return 0;}
static uint32_t checksum(const void *data,size_t size){const unsigned char *p=data;uint32_t h=2166136261u;while(size--)h=(h^*p++)*16777619u;return h;}
int gp_validate_name(const char *key){
 if(!key){errno=EINVAL;return -1;}size_t n=strnlen(key,GP_NAME_MAX+1);
 if(!n||n>GP_NAME_MAX||key[0]=='.'||key[n-1]=='.'||strstr(key,"..")){errno=n>GP_NAME_MAX?ENAMETOOLONG:EINVAL;return -1;}
 for(size_t i=0;i<n;i++){unsigned char c=key[i];if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='-'||c=='.'||c==':'||c=='@')){errno=EINVAL;return -1;}}return 0;
}
int gp_validate_value(const char *value){
 if(!value){errno=EINVAL;return -1;}size_t n=strnlen(value,GP_VALUE_MAX+1);if(n>GP_VALUE_MAX){errno=E2BIG;return -1;}
 const unsigned char *p=(const unsigned char*)value,*end=p+n;
 while(p<end){uint32_t c=*p++;unsigned more;
  if(c<0x80)continue;if(c>=0xc2&&c<=0xdf){more=1;c&=31;}else if(c>=0xe0&&c<=0xef){more=2;c&=15;}else if(c>=0xf0&&c<=0xf4){more=3;c&=7;}else{errno=EILSEQ;return -1;}
  if((size_t)(end-p)<more){errno=EILSEQ;return -1;}unsigned count=more;
  while(more--){if((*p&0xc0)!=0x80){errno=EILSEQ;return -1;}c=(c<<6)|(*p++&63);}
  if((count==2&&c<0x800)||(count==3&&c<0x10000)||(c>=0xd800&&c<=0xdfff)||c>0x10ffff){errno=EILSEQ;return -1;}
 }return 0;
}
static int persist_open(const char *root){
 char path[PATH_MAX];if(snprintf(path,sizeof(path),"%s/data",root)>=(int)sizeof(path)){errno=ENAMETOOLONG;return -1;}
 int data=open(path,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);if(data<0)return -1;
 if(mkdirat(data,"property",0700)&&errno!=EEXIST){close(data);return -1;}
 persistence_dir=openat(data,"property",O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);close(data);if(persistence_dir<0)return -1;
 struct stat st;if(fstat(persistence_dir,&st)||st.st_uid!=getuid()||(st.st_mode&0022)){errno=EACCES;return -1;}
 persistence_lock=openat(persistence_dir,"keal_vm-properties.lock",O_RDWR|O_CREAT|O_NOFOLLOW|O_CLOEXEC,0600);
 if(persistence_lock<0)return -1;
 struct stat lockstat;if(fstat(persistence_lock,&lockstat)||!S_ISREG(lockstat.st_mode)||lockstat.st_uid!=getuid()||(lockstat.st_mode&0022)){errno=EACCES;return -1;}
 if(flock(persistence_lock,LOCK_EX|LOCK_NB)){errno=EBUSY;return -1;}
 // Exclusive writer lock means these recognized temporary commits cannot
 // belong to a live writer. Never touch unknown files or committed values.
 int temporary_fd=dup(persistence_dir);if(temporary_fd<0)return -1;
 DIR *temporary=fdopendir(temporary_fd);if(!temporary){int saved=errno;close(temporary_fd);errno=saved;return -1;}struct dirent *entry;
 while((entry=readdir(temporary))){size_t n=strlen(entry->d_name);if(n>(sizeof(".keal_vm-properties-")-1)+4&&!strncmp(entry->d_name,".keal_vm-properties-",sizeof(".keal_vm-properties-")-1)&&!strcmp(entry->d_name+n-4,".tmp")){
   struct stat stale;if(!fstatat(persistence_dir,entry->d_name,&stale,AT_SYMLINK_NOFOLLOW)&&S_ISREG(stale.st_mode)&&stale.st_uid==getuid())unlinkat(persistence_dir,entry->d_name,0);
 }}closedir(temporary);
 int fd=openat(persistence_dir,"keal_vm-persistent-v1.bin",O_RDONLY|O_NOFOLLOW|O_CLOEXEC);if(fd<0)return errno==ENOENT?0:-1;
 struct persist_header h;
 if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_uid!=getuid()||(st.st_mode&0022)||read_all(fd,&h,sizeof(h))||h.magic!=GP_PERSIST_MAGIC||h.version!=1||h.count>GP_PERSIST_MAX||st.st_size!=(off_t)(sizeof(h)+h.count*sizeof(saved[0]))||read_all(fd,saved,h.count*sizeof(saved[0]))||checksum(saved,h.count*sizeof(saved[0]))!=h.checksum){close(fd);errno=EBADMSG;return -1;}
 close(fd);saved_count=h.count;
 for(unsigned i=0;i<saved_count;i++){
  if(!memchr(saved[i].key,0,sizeof(saved[i].key))||!memchr(saved[i].value,0,sizeof(saved[i].value))||strncmp(saved[i].key,"persist.",8)||gp_validate_name(saved[i].key)||gp_validate_value(saved[i].value)){errno=EBADMSG;return -1;}
  for(unsigned j=0;j<i;j++)if(!strcmp(saved[i].key,saved[j].key)){errno=EBADMSG;return -1;}
 }return 0;
}
static int persist_commit(const char *key,const char *value){
 unsigned slot=saved_count;for(unsigned i=0;i<saved_count;i++)if(!strcmp(saved[i].key,key)){slot=i;break;}
 unsigned count=saved_count+(slot==saved_count);if(count>GP_PERSIST_MAX){errno=ENOSPC;return -1;}
 struct persistent *next=calloc(count,sizeof(*next));if(!next)return -1;memcpy(next,saved,saved_count*sizeof(*next));
 memset(&next[slot],0,sizeof(next[slot]));strcpy(next[slot].key,key);strcpy(next[slot].value,value);
 struct persist_header h={GP_PERSIST_MAGIC,1,count,checksum(next,count*sizeof(*next))};char temp[112];
 const char *token=getenv("KEAL_VM_BINDER_TOKEN");snprintf(temp,sizeof(temp),".keal_vm-properties-%ld-%.16s.tmp",(long)getpid(),token?token:"missing");
 int fd=openat(persistence_dir,temp,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
 if(fd<0){free(next);return -1;}int result=write_all(fd,&h,sizeof(h))||write_all(fd,next,count*sizeof(*next))||fsync(fd);int saved_errno=errno;
 if(close(fd)&&!result){result=-1;saved_errno=errno;}
 if(!result&&renameat(persistence_dir,temp,persistence_dir,"keal_vm-persistent-v1.bin")){result=-1;saved_errno=errno;}
 if(!result&&fsync(persistence_dir)){result=-1;saved_errno=errno;fatal_state=1;fprintf(stderr,"GUEST_PROPERTY_DURABILITY_UNCERTAIN directory_sync_failed errno=%d\n",saved_errno);}
 if(result){unlinkat(persistence_dir,temp,0);free(next);errno=saved_errno?saved_errno:EIO;return -1;}
 memcpy(saved,next,count*sizeof(*next));saved_count=count;free(next);return 0;
}
static int apply(const char *key,const char *value){
 const struct gp_native_api *a=gp_native();const prop_info *pi=a->find(key);
 int result=pi?a->update((prop_info*)pi,value,(unsigned)strlen(value)):a->add(key,(unsigned)strlen(key),value,(unsigned)strlen(value));
 if(result){errno=ENOSPC;return -1;}return 0;
}
int gp_service_start(const char *root,const char *area_file){
 if(!area_file||!*area_file)return 0;if(!root||!*root){errno=EINVAL;return -1;}
 area_fd=open(area_file,O_RDWR|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);if(area_fd<0)return -1;
 if(ftruncate(area_fd,GP_AREA_SIZE))return -1;
 shared_area=mmap(NULL,GP_AREA_SIZE,PROT_READ|PROT_WRITE,MAP_SHARED,area_fd,0);if(shared_area==MAP_FAILED)return -1;
 if(gp_area_format(shared_area,GP_AREA_SIZE)||gp_context_attach(shared_area,GP_AREA_SIZE)||persist_open(root))return -1;
 guest_property_store initial={0};char error[512];if(guest_properties_load(&initial,root,error,sizeof(error))){fprintf(stderr,"GUEST_PROPERTY_IMAGE_LOAD_ERROR %s\n",error);return -1;}
 for(size_t i=0;i<initial.count;i++)if(apply(initial.items[i].key,initial.items[i].value)){guest_properties_free(&initial);return -1;}
 seeded=(unsigned)initial.count;guest_properties_free(&initial);
 const char *display_profile=getenv("KEAL_VM_DISPLAY_PROFILE");
 if(display_profile){
  int original_stream=!strcmp(display_profile,"redroid-cpu-stream-rgba-v2");
  if(!original_stream&&strcmp(display_profile,"redroid-cpu-rgba-v1")){errno=ENOTSUP;return -1;}
  /* Guest configuration for a real software display, not measured hardware or
   * a service-ready/boot-completed property. Original guest ELF is untouched. */
  const char *names[]={"ro.hardware.egl","ro.hardware.gralloc","ro.hardware.vulkan","ro.sf.lcd_density","debug.renderengine.backend","ro.boot.redroid_width","ro.boot.redroid_height","ro.boot.redroid_fps","ro.boot.use_redroid_stream","debug.sf.nobootanimation"};
  /* The stock 512px boot mask is drawn at native size. Keep 3:5 while
   * leaving 32px on each side before the image reaches the host. */
  const char *width=original_stream?"576":"480", *height=original_stream?"960":"800";
  const char *values[]={"angle","redroid","pastel","160","gles",width,height,"30",original_stream?"1":"0","0"};
  for(unsigned i=0;i<sizeof(names)/sizeof(names[0]);i++)if(apply(names[i],values[i]))return -1;
  fprintf(stderr,"GUEST_SOFTWARE_DISPLAY_CONFIG width=%s height=%s fps=30 format=RGBA8888 stream=authenticated_host_CPU_copy original_HWC_stream=%d kernel_display_claim=no desktop_verified=no\n",width,height,original_stream);
 }
 for(unsigned i=0;i<saved_count;i++)if(apply(saved[i].key,saved[i].value))return -1;
 // Listener was actually bound before initialization; requests are accepted only
 // after initialization returns. This is component readiness, NOT full boot.
 if(apply("servicemanager.ready","true")||fchmod(area_fd,0400))return -1;
 enabled=1;fprintf(stderr,"GUEST_PROPERTY_SERVICE_READY schema=%u uid=%u seeded=%u persistent=%u area_bytes=%u original_bionic=yes\n",GP_SCHEMA_VERSION,(unsigned)getuid(),seeded,saved_count,GP_AREA_SIZE);fflush(stderr);return 0;
}
static int set_property(const char *key,const char *value){
 if(!enabled){errno=ENODEV;return -1;}
 if(gp_validate_name(key)||gp_validate_value(value))return -1;
 if(!strncmp(key,"ro.",3)){errno=EROFS;return -1;}
 if(!strcmp(key,"servicemanager.ready")){errno=EACCES;return -1;}
 if(!strncmp(key,"ctl.",4)||!strncmp(key,"selinux.",8)||!strcmp(key,"sys.powerctl")){errno=ENOTSUP;return -1;}
 const prop_info *pi=gp_native()->find(key);
 // Single native mutator. This conservative upper bound reserves all possible
 // trie/name/record allocation BEFORE a durable persistent commit.
 size_t reserve=128+(strlen(key)+1)*32;
 if(!pi&&(size_t)shared_area->used+reserve>GP_AREA_SIZE-sizeof(*shared_area)){errno=ENOSPC;return -1;}
 if(!strncmp(key,"persist.",8)&&persist_commit(key,value))return -1;
 if(apply(key,value)){if(!strncmp(key,"persist.",8))fatal_state=1;return -1;}
 // Do not log property VALUES (may contain user data). Keys are enough to
 // establish the actual SystemServer startup boundary.
 fprintf(stderr,"GUEST_PROPERTY_COMMIT key=%s durable=%s serial=%u\n",key,!strncmp(key,"persist.",8)?"yes":"not_requested",gp_native()->area_serial());fflush(stderr);return 0;
}
static void count_property(const prop_info *pi,void *cookie){(void)pi;(*(uint32_t*)cookie)++;}
int gp_service_message(const struct pb_message *request,struct pb_message *reply){
 if(request->op!=GP_META_OP&&request->op!=GP_SET_OP)return 0;
 if(!enabled){reply->status=ENODEV;return 1;}
 if(request->objects){reply->status=EINVAL;return 1;}
 if(request->op==GP_META_OP){
  if(request->size){reply->status=EINVAL;return 1;}struct stat st;if(fstat(area_fd,&st)){reply->status=errno;return 1;}
  uint32_t count=0;gp_native()->foreach(count_property,&count);struct gp_metadata m={GP_SCHEMA_VERSION,GP_AREA_SIZE,(uint64_t)st.st_dev,(uint64_t)st.st_ino,(uint32_t)st.st_uid,count};reply->size=sizeof(m);memcpy(reply->data,&m,sizeof(m));return 1;
 }
 size_t k=request->code,v=request->flags;
 if(!k||k>GP_NAME_MAX||v>GP_VALUE_MAX||request->size!=k+v+2||request->data[k]||request->data[k+v+1]||memchr(request->data,0,k)||memchr(request->data+k+1,0,v)){reply->status=EINVAL;return 1;}
 if(set_property((const char*)request->data,(const char*)request->data+k+1))reply->status=errno?errno:EIO;return 1;
}
int gp_service_fatal(void){return fatal_state;}
