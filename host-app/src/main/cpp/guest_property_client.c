/* Original private property client. Reads/waits are zero-IPC ORIGINAL Bionic;
 * writes connect/authenticate per operation (fork-safe; no inherited RPC lock).
 * No fallback to host properties or fake write success. */
#define _GNU_SOURCE 1
#include "guest_property_service.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <unistd.h>
static int request(struct pb_message *m){
 const char *socket_name=guest_boot_environment("KEAL_VM_BINDER_SOCKET"),*token=guest_boot_environment("KEAL_VM_BINDER_TOKEN");
 if(!socket_name||!token||strlen(token)!=PB_TOKEN){errno=ENODEV;return -1;}
 int fd=socket(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0);if(fd<0)return -1;
 struct sockaddr_un address;socklen_t length;
 struct timeval timeout={2,0};if(setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout))||setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof(timeout))||pb_address(socket_name,&address,&length)||connect(fd,(struct sockaddr*)&address,length)){int e=errno;close(fd);errno=e;return -1;}
 struct ucred peer;socklen_t peersize=sizeof(peer);if(getsockopt(fd,SOL_SOCKET,SO_PEERCRED,&peer,&peersize)||peer.uid!=getuid()){close(fd);errno=EACCES;return -1;}
 struct pb_message *hello=calloc(1,sizeof(*hello));if(!hello){close(fd);return -1;}pb_init(hello,PB_HELLO);hello->kind=GP_CLIENT_KIND;hello->size=PB_TOKEN;memcpy(hello->data,token,PB_TOKEN);
 int result=pb_send(fd,hello)||pb_recv(fd,hello,0);if(!result&&(hello->op!=PB_ACK||hello->status)){errno=hello->status?hello->status:EPROTO;result=-1;}
 if(!result){result=pb_send(fd,m)||pb_recv(fd,m,0);if(!result&&(m->op!=PB_ACK||m->status)){errno=m->status?m->status:EPROTO;result=-1;}}
 int saved=errno;free(hello);close(fd);errno=saved;return result?-1:0;
}
int gp_client_attach(void){
 const char *path=guest_boot_environment("KEAL_VM_PROPERTY_FILE");if(!path||!*path){errno=ENODEV;return -1;}
 struct pb_message *m=calloc(1,sizeof(*m));if(!m)return -1;pb_init(m,GP_META_OP);
 if(request(m)){free(m);return -1;}
 struct gp_metadata meta;if(m->size!=sizeof(meta)){free(m);errno=EPROTO;return -1;}memcpy(&meta,m->data,sizeof(meta));free(m);
 if(meta.schema!=GP_SCHEMA_VERSION||meta.size!=GP_AREA_SIZE||meta.uid!=getuid()){errno=EPROTO;return -1;}
 int fd=(int)syscall(SYS_openat,AT_FDCWD,path,O_RDONLY|O_NOFOLLOW|O_CLOEXEC,0);if(fd<0)return -1;struct stat st;
 if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_uid!=getuid()||(st.st_mode&0022)||st.st_size!=GP_AREA_SIZE||(uint64_t)st.st_dev!=meta.device||(uint64_t)st.st_ino!=meta.inode){close(fd);errno=EACCES;return -1;}
 void *area=(void*)syscall(SYS_mmap,NULL,GP_AREA_SIZE,PROT_READ,MAP_SHARED,fd,0);int saved=errno;close(fd);errno=saved;
 if(area==MAP_FAILED)return -1;if(gp_context_attach(area,GP_AREA_SIZE)){saved=errno;munmap(area,GP_AREA_SIZE);errno=saved;return -1;}
 char sdk[PROP_VALUE_MAX];gp_native()->get("ro.build.version.sdk",sdk);
 fprintf(stderr,"GUEST_BOOT_PROPERTIES_READY mode=native-shared-live properties=%u sdk=%s authenticated=yes mapping=read-only host_fallback=no\n",meta.properties,sdk);fflush(stderr);return 0;
}
int gp_client_set(const char *key,const char *value){
 if(!key||!value){errno=EINVAL;return -1;}size_t k=strnlen(key,GP_NAME_MAX+1),v=strnlen(value,GP_VALUE_MAX+1);
 if(!k||k>GP_NAME_MAX||v>GP_VALUE_MAX){errno=EINVAL;return -1;}
 struct pb_message *m=calloc(1,sizeof(*m));if(!m)return -1;pb_init(m,GP_SET_OP);m->code=(uint32_t)k;m->flags=(uint32_t)v;m->size=(uint32_t)(k+v+2);memcpy(m->data,key,k+1);memcpy(m->data+k+1,value,v+1);
 int result=request(m),saved=errno;free(m);errno=saved;return result;
}
