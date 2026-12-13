#define _GNU_SOURCE 1
#include "private_binder.h"
#include <assert.h>
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>

static size_t descriptors(void) {
    DIR *dir=opendir("/proc/self/fd");
    assert(dir);
    size_t count=0;
    while(readdir(dir))count++;
    closedir(dir);
    return count;
}

static void send_packet(int socket, const void *data, size_t data_size, int fd, size_t fd_count) {
    struct iovec io={(void*)data,data_size};
    union {struct cmsghdr aligned; unsigned char bytes[CMSG_SPACE(sizeof(int)*65)];} control={0};
    struct msghdr msg={.msg_iov=&io,.msg_iovlen=1,.msg_control=control.bytes,.msg_controllen=CMSG_SPACE(sizeof(int)*fd_count)};
    struct cmsghdr *header=CMSG_FIRSTHDR(&msg);
    header->cmsg_level=SOL_SOCKET;
    header->cmsg_type=SCM_RIGHTS;
    header->cmsg_len=CMSG_LEN(sizeof(int)*fd_count);
    for(size_t i=0;i<fd_count;i++)memcpy(CMSG_DATA(header)+i*sizeof(int),&fd,sizeof(fd));
    assert(sendmsg(socket,&msg,0)==(ssize_t)data_size);
}

int main(void) {
    int pair[2];
    assert(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,pair));
    int fd=open("/dev/null",O_RDONLY|O_CLOEXEC);
    assert(fd>=0);
    struct pb_message *out=calloc(1,sizeof(*out)+1),*in=malloc(sizeof(*in));
    assert(out&&in);
    pb_init(out,PB_TX);
    out->fd_count=1;
    out->fd_owned=UINT64_MAX;
    out->fds[0]=fd;
    size_t baseline=descriptors();
    assert(!pb_send(pair[0],out));
    assert(!pb_recv(pair[1],in,0)&&in->fd_count==1&&in->fd_owned==1);
    assert(in->fds[0]!=fd&&(fcntl(in->fds[0],F_GETFD)&FD_CLOEXEC));
    pb_close_owned(in);
    assert(descriptors()==baseline);
    for(unsigned scenario=0;scenario<4;scenario++){
        size_t bytes=sizeof(*out);
        size_t count=1;
        out->fd_count=1;
        if(scenario==0)bytes--;
        if(scenario==1)bytes++;
        if(scenario==2)count=65;
        if(scenario==3)out->fd_count=2;
        send_packet(pair[0],out,bytes,fd,count);
        assert(pb_recv(pair[1],in,0)==-1&&errno==EPROTO);
        assert(descriptors()==baseline);
    }
    free(in);
    free(out);
    close(fd);
    close(pair[0]);
    close(pair[1]);
    puts("PRIVATE_TRANSPORT_CLOEXEC_TRUNCATION_AND_COUNT_CLEANUP_OK");
}
