/* Bounded synchronous CPU presentation to the authenticated host frame sink.
 * Pinned Redroid gralloc supports 2-pixel-aligned RGBA8888 layout; original
 * gralloc alloc disassembly 0x49c0..0x49ec establishes stride and extent.
 * This profile is RGBA8888 ONLY. New formats need explicit metadata negotiation.
 * Do not infer geometry from file size or claim zero-copy/GPU acceleration. */
#include "guest_display_protocol.h"
#include <sys/socket.h>
#include <sys/un.h>
static int composer_display_fd=-1;
static uint64_t composer_display_sequence;
static void composer_display_disconnect(void){if(composer_display_fd>=0)close(composer_display_fd);composer_display_fd=-1;}
static int composer_display_send(struct backend *b,int frame_fd){
 const char *name=guest_boot_environment("KEAL_VM_DISPLAY_SOCKET"),*token=guest_boot_environment("KEAL_VM_DISPLAY_TOKEN");
 if(frame_fd<0)return 4;
 if(!name||!*name||!token||strlen(name)>100||strlen(token)!=32)return 4;
 if(!b->display_target_live)return 7;
 struct target_slot *slot=&b->targets[b->display_target_slot];if(!slot->used)return 7;
 int (*active)(void*,uint64_t,uint32_t*)=(void*)b->hwc->function(b->hwc,7);
 int (*attribute)(void*,uint64_t,uint32_t,int32_t,int32_t*)=(void*)b->hwc->function(b->hwc,11);
 uint32_t config;int32_t width,height;
 if(!active||!attribute||active(b->hwc,b->display,&config)||attribute(b->hwc,b->display,config,1,&width)||attribute(b->hwc,b->display,config,2,&height)||width<=0||height<=0)return 6;
 int32_t bytes=slot->wire.data[3],offset=slot->wire.data[4];
 if(bytes<=offset||offset<0)return 4;
 struct vm_display_frame frame={.magic=VM_DISPLAY_MAGIC,.version=1,.width=(uint32_t)width,.height=(uint32_t)height,.stride=((uint32_t)width+1)&~1u,.format=1,.sequence=++composer_display_sequence,.offset=(uint32_t)offset,.bytes=(uint32_t)(bytes-offset)};
 memcpy(frame.token,token,32);if(!vm_display_dimensions(&frame))return 4;
 if(composer_display_fd<0){
  int fd=socket(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0);if(fd<0)return 6;
  struct sockaddr_un a={.sun_family=AF_UNIX};memcpy(a.sun_path+1,name,strlen(name));
  if(connect(fd,(struct sockaddr*)&a,(socklen_t)(offsetof(struct sockaddr_un,sun_path)+1+strlen(name)))){close(fd);return 6;}
  struct ucred peer;socklen_t length=sizeof(peer);struct timeval timeout={.tv_sec=2};
  if(getsockopt(fd,SOL_SOCKET,SO_PEERCRED,&peer,&length)||length!=sizeof(peer)||peer.uid!=getuid()||
     setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof(timeout))||setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout))){close(fd);return 6;}
  composer_display_fd=fd;
 }
 struct iovec iov={&frame,sizeof(frame)};union {struct cmsghdr align;unsigned char bytes[CMSG_SPACE(sizeof(int))];} control;memset(&control,0,sizeof(control));
 struct msghdr msg={.msg_iov=&iov,.msg_iovlen=1,.msg_control=control.bytes,.msg_controllen=sizeof(control)};struct cmsghdr *c=CMSG_FIRSTHDR(&msg);c->cmsg_level=SOL_SOCKET;c->cmsg_type=SCM_RIGHTS;c->cmsg_len=CMSG_LEN(sizeof(int));memcpy(CMSG_DATA(c),&frame_fd,sizeof(int));
 ssize_t n;do{n=sendmsg(composer_display_fd,&msg,MSG_NOSIGNAL);}while(n<0&&errno==EINTR);
 int32_t ack=-1;if(n==sizeof(frame))do{n=recv(composer_display_fd,&ack,sizeof(ack),0);}while(n<0&&errno==EINTR);
 if(n!=sizeof(ack)||ack){fprintf(stderr,"GUEST_HOST_FRAME_COPY_FAILED seq=%llu ack=%d errno=%d\n",(unsigned long long)frame.sequence,ack,errno);composer_display_disconnect();return 6;}
 if(frame.sequence<=3||frame.sequence%120==0)fprintf(stderr,"GUEST_HOST_FRAME_COPIED seq=%llu geometry=%ux%u stride=%u CPU_RGBA8888=yes desktop_verified=no original_stream_fd_verified=%d\n",(unsigned long long)frame.sequence,frame.width,frame.height,frame.stride,b->stream.fd>=0);
 return 0;
}
