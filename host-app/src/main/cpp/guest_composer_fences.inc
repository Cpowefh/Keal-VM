/* CPU-backed Composer acquire synchronization. Never fabricate sync_file FDs
 * or pass an unsignaled producer buffer to the original HAL. The kernel ioctl
 * validates the actual file; readability alone (pipe/eventfd) is insufficient.
 * One bounded MONOTONIC deadline is shared by ALL buffers in a command. This
 * restricted engine returns NO_RESOURCES on timeout before any HWC mutation;
 * it does not claim the asynchronous/fence-export contract of a complete HAL.
 * Each imported AParcel duplicate remains owned by pending_target cleanup. */
#define COMPOSER_ACQUIRE_BUDGET_MS 250
static int acquire_fence_state(int fd,int *state){
 if(fd<0){*state=1;return 0;}
 struct sync_file_info info={0};int result;unsigned attempts=0;
 /* Bound interrupted metadata queries too; preflight cannot spin forever. */
 do result=ioctl(fd,SYNC_IOC_FILE_INFO,&info);while(result<0&&errno==EINTR&&++attempts<8);
 if(result<0)return errno==ENOMEM||errno==EINTR?6:errno==EBADF?4:8;
 if(info.status<0)return 4;
 if(info.status>1)return 4;
 *state=info.status;return 0;
}
static int preflight_acquire_fence(int fd){int state;return acquire_fence_state(fd,&state);}
static int64_t acquire_monotonic_ns(void){struct timespec now;if(clock_gettime(CLOCK_MONOTONIC,&now))return -1;return (int64_t)now.tv_sec*1000000000LL+now.tv_nsec;}
static int await_acquire_fence(int fd,int64_t deadline){
 if(fd<0)return 0;
 for(;;){
  int state,error=acquire_fence_state(fd,&state);if(error)return error;if(state==1)return 0;
  int64_t now=acquire_monotonic_ns();if(now<0)return 6;int64_t remaining_ns=deadline-now;if(remaining_ns<=0)return 6;
  int milliseconds=(int)((remaining_ns+999999LL)/1000000LL);
  struct pollfd wait={.fd=fd,.events=POLLIN};int ready=poll(&wait,1,milliseconds);
  if(ready<0){if(errno==EINTR)continue;return 6;}
  if(!ready)continue;
  if(wait.revents&POLLNVAL)return 4;
  /* A kernel fence can wake with an error. Re-query its real status rather
   * than interpreting readability or POLLERR as successful completion. */
  if(wait.revents&(POLLIN|POLLERR|POLLHUP)){
   error=acquire_fence_state(fd,&state);if(error)return error;if(state==1)return 0;return 4;
  }
 }
}
