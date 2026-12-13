/* Deterministic policy-only tests. Syscall responses below are explicit UNIT
 * fixtures, NOT evidence of real sync_file import. Real kernel FDs, private
 * Binder transfer and original HWC are covered by the two integration modes. */
#define _GNU_SOURCE 1
#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <poll.h>
#include <time.h>
#include <linux/sync_file.h>
static int status_value,ioctl_error,ioctl_interrupts,ioctl_calls,poll_calls,clock_error,poll_error,poll_events,after_poll_status;
static int64_t now_ns,poll_advance_ns;static unsigned cases;
static int fixture_ioctl(int fd,unsigned long command,void *arg){assert(fd==123&&command==SYNC_IOC_FILE_INFO);ioctl_calls++;if(ioctl_interrupts){ioctl_interrupts--;errno=EINTR;return -1;}if(ioctl_error){errno=ioctl_error;return -1;}((struct sync_file_info*)arg)->status=status_value;return 0;}
static int fixture_clock(clockid_t id,struct timespec *t){assert(id==CLOCK_MONOTONIC);if(clock_error){errno=EIO;return -1;}t->tv_sec=now_ns/1000000000LL;t->tv_nsec=now_ns%1000000000LL;return 0;}
static int fixture_poll(struct pollfd *p,nfds_t n,int timeout){assert(n==1&&p->fd==123&&p->events==POLLIN&&timeout>0&&timeout<=250);poll_calls++;now_ns+=poll_advance_ns?poll_advance_ns:(int64_t)timeout*1000000LL;if(poll_error){errno=poll_error;poll_error=0;return -1;}status_value=after_poll_status;p->revents=(short)poll_events;return poll_events?1:0;}
#define ioctl fixture_ioctl
#define clock_gettime fixture_clock
#define poll fixture_poll
#include "guest_composer_fences.inc"
#undef ioctl
#undef clock_gettime
#undef poll
static void reset(void){status_value=ioctl_error=ioctl_interrupts=ioctl_calls=poll_calls=clock_error=poll_error=poll_events=after_poll_status=0;now_ns=poll_advance_ns=0;cases++;}
int main(void){int state=-1;
 reset();assert(acquire_fence_state(-1,&state)==0&&state==1&&!ioctl_calls);
 reset();status_value=1;assert(preflight_acquire_fence(123)==0&&ioctl_calls==1);
 reset();assert(preflight_acquire_fence(123)==0); /* pending is valid, not completed */
 reset();ioctl_error=ENOTTY;assert(preflight_acquire_fence(123)==8);
 reset();ioctl_error=ENOMEM;assert(preflight_acquire_fence(123)==6);
 reset();ioctl_error=EBADF;assert(preflight_acquire_fence(123)==4);
 reset();ioctl_error=EINVAL;assert(preflight_acquire_fence(123)==8);
 reset();status_value=-EIO;assert(preflight_acquire_fence(123)==4);
 reset();status_value=2;assert(preflight_acquire_fence(123)==4);
 reset();status_value=1;ioctl_interrupts=2;assert(preflight_acquire_fence(123)==0&&ioctl_calls==3);
 reset();ioctl_interrupts=64;assert(preflight_acquire_fence(123)==6&&ioctl_calls==8);
 reset();assert(await_acquire_fence(-1,0)==0&&!ioctl_calls);
 reset();status_value=1;assert(await_acquire_fence(123,-1)==0&&!poll_calls); /* already complete */
 reset();assert(await_acquire_fence(123,0)==6&&!poll_calls);
 reset();clock_error=1;assert(await_acquire_fence(123,1000000)==6&&!poll_calls);
 reset();assert(await_acquire_fence(123,250000000)==6&&poll_calls==1&&now_ns==250000000);
 reset();poll_events=POLLIN;after_poll_status=1;poll_advance_ns=50000000;assert(await_acquire_fence(123,250000000)==0&&now_ns==50000000);
 reset();poll_events=POLLIN;after_poll_status=-EIO;assert(await_acquire_fence(123,250000000)==4);
 reset();poll_events=POLLERR;assert(await_acquire_fence(123,250000000)==4);
 reset();poll_events=POLLHUP;assert(await_acquire_fence(123,250000000)==4);
 reset();poll_events=POLLNVAL;assert(await_acquire_fence(123,250000000)==4);
 reset();poll_error=EIO;assert(await_acquire_fence(123,250000000)==6);
 reset();poll_error=EINTR;poll_advance_ns=100000000;assert(await_acquire_fence(123,250000000)==6&&poll_calls==3&&now_ns==300000000); /* interruption cannot restart deadline */
 reset();poll_events=POLLIN;after_poll_status=1;poll_advance_ns=180000000;assert(await_acquire_fence(123,250000000)==0);status_value=0;poll_events=0;after_poll_status=0;poll_advance_ns=0;assert(await_acquire_fence(123,250000000)==6&&now_ns==250000000); /* shared across buffers */
 printf("COMPOSER_ACQUIRE_POLICY_UNIT_OK cases=%u ioctl_failure_and_negative_status=yes readability_not_success=yes EINTR_does_not_extend_deadline=yes one_deadline_across_buffers=yes unit_syscall_fixture=yes real_kernel_proof=separate_integration desktop_verified=no\n",cases);return 0;
}
