#define _GNU_SOURCE 1
#include <errno.h>
#include <fcntl.h>
#include <linux/ashmem.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <unistd.h>

extern int ashmem_create_region(const char *name, size_t size) __attribute__((weak));
extern int ashmem_valid(int fd) __attribute__((weak));

static int fail(const char *what) { fprintf(stderr,"PROBE_FAIL %s errno=%d %s\n",what,errno,strerror(errno));return 1; }
static int has_exec_mapping(const void *address) {
    FILE *f=fopen("/proc/self/maps","r");if(!f)return -1;
    char line[8192];uintptr_t needle=(uintptr_t)address;int result=0;
    while(fgets(line,sizeof(line),f)){
        unsigned long long lo=0,hi=0;char perms[5]={0};
        if(sscanf(line,"%llx-%llx %4s",&lo,&hi,perms)==3&&needle>=lo&&needle<hi){result=strchr(perms,'x')?1:0;break;}
    }
    fclose(f);return result;
}
static int transfer_fd(int sock,int fd) {
    char byte='F';struct iovec io={&byte,1};char control[CMSG_SPACE(sizeof(int))];memset(control,0,sizeof(control));
    struct msghdr m={0};m.msg_iov=&io;m.msg_iovlen=1;m.msg_control=control;m.msg_controllen=sizeof(control);
    struct cmsghdr *c=CMSG_FIRSTHDR(&m);c->cmsg_level=SOL_SOCKET;c->cmsg_type=SCM_RIGHTS;c->cmsg_len=CMSG_LEN(sizeof(int));memcpy(CMSG_DATA(c),&fd,sizeof(fd));
    return sendmsg(sock,&m,0)==1?0:-1;
}
static int receive_fd(int sock) {
    char byte;struct iovec io={&byte,1};char control[CMSG_SPACE(sizeof(int))];memset(control,0,sizeof(control));
    struct msghdr m={0};m.msg_iov=&io;m.msg_iovlen=1;m.msg_control=control;m.msg_controllen=sizeof(control);
    if(recvmsg(sock,&m,0)!=1)return -1;struct cmsghdr *c=CMSG_FIRSTHDR(&m);
    if(!c||c->cmsg_level!=SOL_SOCKET||c->cmsg_type!=SCM_RIGHTS)return -1;
    int fd=-1;memcpy(&fd,CMSG_DATA(c),sizeof(fd));return fd;
}
int main(void) {
    if(!ashmem_create_region||!ashmem_valid){fprintf(stderr,"PROBE_FAIL preload_symbols_missing\n");return 1;}
    int fd=ashmem_create_region("keal_vm-ashmem-probe",4096);
    if(fd<0)return fail("ashmem_create_region");
    struct stat st;if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size!=4096)return fail("file_backend_fstat");
    if(ashmem_valid(fd)!=1)return fail("ashmem_valid");
    int size=ioctl(fd,ASHMEM_GET_SIZE);if(size!=4096){errno=EPROTO;return fail("ASHMEM_GET_SIZE");}
    char name[ASHMEM_NAME_LEN]={0};if(ioctl(fd,ASHMEM_GET_NAME,name)||strcmp(name,"keal_vm-ashmem-probe"))return fail("ASHMEM_GET_NAME");
    int prot=ioctl(fd,ASHMEM_GET_PROT_MASK);if(prot!=(PROT_READ|PROT_WRITE)){errno=EPROTO;return fail("ASHMEM_GET_PROT_MASK");}
    void *rw=mmap(NULL,4096,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);if(rw==MAP_FAILED)return fail("rw_map");
    memcpy(rw,"shared-file-ok",15);
    void *rx=mmap(NULL,4096,PROT_READ|PROT_EXEC,MAP_SHARED,fd,0);if(rx==MAP_FAILED)return fail("rx_request_downgrade");
    if(has_exec_mapping(rx)!=0){errno=EPERM;return fail("mmap_exec_was_not_removed");}
    if(mprotect(rx,4096,PROT_READ|PROT_EXEC)||has_exec_mapping(rx)!=0){errno=EPERM;return fail("mprotect_exec_was_not_removed");}

    int sockets[2];if(socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,sockets))return fail("socketpair");
    pid_t child=fork();if(child<0)return fail("fork");
    if(child==0){close(sockets[0]);int received=receive_fd(sockets[1]);if(received<0)_exit(31);
        struct stat cs;if(fstat(received,&cs)||!S_ISREG(cs.st_mode)||cs.st_size!=4096)_exit(32);
        void *map=mmap(NULL,4096,PROT_READ|PROT_EXEC,MAP_SHARED,received,0);if(map==MAP_FAILED)_exit(33);
        if(strcmp((char*)map,"shared-file-ok")||has_exec_mapping(map)!=0)_exit(34);
        if(mprotect(map,4096,PROT_READ|PROT_EXEC)||has_exec_mapping(map)!=0)_exit(35);
        _exit(0);
    }
    close(sockets[1]);if(transfer_fd(sockets[0],fd))return fail("SCM_RIGHTS_send");close(sockets[0]);
    int status=0;if(waitpid(child,&status,0)<0)return fail("waitpid");
    if(!WIFEXITED(status)||WEXITSTATUS(status)!=0){fprintf(stderr,"PROBE_FAIL SCM_RIGHTS_child status=0x%x\n",status);return 1;}

    int opened=open("/dev/ashmem",O_RDWR|O_CLOEXEC);
    if(opened<0)return fail("open_dev_ashmem_backend");
    char direct_name[ASHMEM_NAME_LEN]={0};strncpy(direct_name,"open-ioctl-probe",sizeof(direct_name)-1);
    if(ioctl(opened,ASHMEM_SET_NAME,direct_name)||ioctl(opened,ASHMEM_SET_SIZE,(size_t)12345))return fail("open_ioctl_setup");
    if(ioctl(opened,ASHMEM_GET_SIZE)!=12345||ashmem_valid(opened)!=1)return fail("open_ioctl_backend_state");
    close(opened);

    if(ioctl(fd,ASHMEM_SET_PROT_MASK,(unsigned long)PROT_READ))return fail("ASHMEM_SET_PROT_MASK_readonly");
    if(ioctl(fd,ASHMEM_GET_PROT_MASK)!=PROT_READ){errno=EPROTO;return fail("effective_protection_mask");}
    errno=0;void *write_map=mmap(NULL,4096,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);
    if(write_map!=MAP_FAILED||errno!=EACCES){if(write_map!=MAP_FAILED)munmap(write_map,4096);errno=EPROTO;return fail("readonly_mask_not_enforced");}

    /* Demonstrate the accepted boundary: a raw syscall bypasses the libc shim.
       This only creates an executable mapping; the probe never executes it. */
    errno=0;void *raw=(void*)syscall(SYS_mmap,NULL,4096,PROT_READ|PROT_EXEC,MAP_SHARED,fd,0);
    if(raw==MAP_FAILED)printf("RAW_SYSCALL_RX_MAP=denied errno=%d\n",errno);
    else {printf("RAW_SYSCALL_RX_MAP=allowed exec_mapping=%d (not executed)\n",has_exec_mapping(raw));syscall(SYS_munmap,raw,4096);}
    munmap(rx,4096);munmap(rw,4096);close(fd);
    printf("ASHMEM_FILE_BACKEND_PROBE=PASS size=%d scm_rights=PASS mmap_exec=removed mprotect_exec=removed\n",size);
    return 0;
}
