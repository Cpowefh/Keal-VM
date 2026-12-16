/* Standalone capability observation only. No clock substitution or wake claim. */
#define _GNU_SOURCE 1
#include <assert.h>
#include <errno.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/timerfd.h>
#include <time.h>
#include <unistd.h>
static void observe_alarm(clockid_t id){
 int fd=timerfd_create(id,TFD_NONBLOCK|TFD_CLOEXEC);int status=fd<0?errno:0;
 if(fd>=0)assert(!close(fd));
 printf("TIMERFD_ALARM_CAPABILITY uid=%u clock=%d errno=%d reason=%s armed=no wakeup_verified=no\n",(unsigned)getuid(),(int)id,status,strerror(status));
}
static void exercise(clockid_t id){
 int fd=timerfd_create(id,TFD_NONBLOCK|TFD_CLOEXEC);assert(fd>=0);
 struct itimerspec timer={.it_value={.tv_nsec=30000000}},disarm={0};
 struct pollfd p={.fd=fd,.events=POLLIN};uint64_t count=0;
 assert(timerfd_settime(fd,0,&timer,NULL)==0);
 assert(poll(&p,1,2000)==1&&(p.revents&POLLIN));assert(read(fd,&count,sizeof(count))==sizeof(count)&&count==1);
 assert(timerfd_settime(fd,0,&timer,NULL)==0);assert(!timerfd_settime(fd,0,&disarm,NULL));
 assert(poll(&p,1,70)==0);assert(read(fd,&count,sizeof(count))==-1&&errno==EAGAIN);
 struct itimerspec later={.it_value={.tv_sec=20}},old={0};
 assert(!timerfd_settime(fd,0,&later,NULL));assert(!timerfd_settime(fd,0,&timer,&old));assert(old.it_value.tv_sec>0);
 assert(poll(&p,1,2000)==1&&(p.revents&POLLIN));assert(read(fd,&count,sizeof(count))==sizeof(count)&&count==1);
 assert(!close(fd));printf("TIMERFD_NON_WAKE_OK clock=%d expiry=yes disarm=yes reschedule=yes wakeup=no framework_fallback_tested=no\n",(int)id);
}
int main(void){observe_alarm(CLOCK_REALTIME_ALARM);observe_alarm(CLOCK_BOOTTIME_ALARM);exercise(CLOCK_REALTIME);exercise(CLOCK_BOOTTIME);exercise(CLOCK_MONOTONIC);return 0;}
