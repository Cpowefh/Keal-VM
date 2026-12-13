#define _GNU_SOURCE 1
#include "kernel_sync_file_fixture.h"
int main(void){
 setvbuf(stdout,NULL,_IONBF,0);struct kernel_fence_source s=kernel_fence_source_open();
 int fd=kernel_fence_create(s);assert(kernel_fence_status(fd)==0);struct pollfd p={.fd=fd,.events=POLLIN};assert(poll(&p,1,0)==0);
 kernel_fence_signal(s,fd);assert(poll(&p,1,100)==1&&(p.revents&POLLIN));assert(kernel_fence_status(fd)==1);close(fd);
 int cancelled=kernel_fence_create(s);assert(kernel_fence_status(cancelled)==0);kernel_fence_source_close(s);p=(struct pollfd){.fd=cancelled,.events=POLLIN};int ready=poll(&p,1,100);int status=kernel_fence_status(cancelled);close(cancelled);
 printf("KERNEL_SYNC_FILE_PRODUCER_OK uid=%d real_SYNC_IOC_FILE_INFO=yes pending_to_signaled=yes source_destroy_poll=%d source_destroy_status=%d no_host_Binder=yes development_fixture_only=yes\n",getuid(),ready,status);return 0;
}
