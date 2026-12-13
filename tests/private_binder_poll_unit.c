/* Actual production broker/readiness over socketpairs, no simulated HAL. */
#define main keal_vm_broker_original_entry
#include "../host-app/src/main/cpp/private_binder_broker.c"
#undef main
#include <assert.h>
#include <poll.h>
static int ready(int fd){struct pollfd p={.fd=fd,.events=POLLIN};return poll(&p,1,0)==1&&(p.revents&POLLIN);}
int main(void){
 for(int i=0;i<PB_CLIENTS;i++)connections[i].fd=-1;
 int control[2],thread[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,control));assert(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,thread));
 processes[0]=(struct process){.used=1,.pid=getpid(),.uid=getuid(),.control=control[0],.max_threads=0};
 connections[0]=(struct connection){.fd=thread[0],.process=0,.hello=1,.looper=1};
 struct pb_message *m=calloc(1,sizeof(*m));assert(m);event_init(m,BR_NOOP);assert(!to_thread(0,m));
 assert(!processes[0].first&&connections[0].first&&ready(control[1]));
 assert(!pb_recv(control[1],m,0)&&m->op==PB_NOTIFY);assert(!ready(control[1]));
 /* No duplicate readiness notification until the owning thread consumes it. */
 flush_process(0);assert(!ready(control[1]));
 pb_init(m,PB_READ);handle(0,m);assert(!pb_recv(thread[1],m,0)&&m->event==BR_NOOP);assert(!connections[0].first&&!ready(control[1]));
 /* Thread-owned work must rearm poll after one returned command. */
 event_init(m,BR_NOOP);assert(!to_thread(0,m));event_init(m,BR_NOOP);assert(!to_thread(0,m));assert(ready(control[1]));assert(!pb_recv(control[1],m,0));
 pb_init(m,PB_READ);handle(0,m);assert(!pb_recv(thread[1],m,0)&&m->event==BR_NOOP);assert(ready(control[1]));assert(!pb_recv(control[1],m,0));
 pb_init(m,PB_READ);handle(0,m);assert(!pb_recv(thread[1],m,0)&&m->event==BR_NOOP);assert(!ready(control[1]));
 /* Nonlooper's outstanding replies never become eligible process poll work. */
 connections[0].looper=0;event_init(m,BR_NOOP);assert(!to_thread(0,m));assert(!ready(control[1]));discard(&connections[0].first,&connections[0].last);
 /* Blocked sync thread must not be mistaken for an idle polling looper. */
 connections[0].looper=1;connections[0].sync=1;event_init(m,BR_NOOP);assert(!to_thread(0,m));assert(!ready(control[1]));discard(&connections[0].first,&connections[0].last);connections[0].sync=0;
 /* Nonblocking poll-drain returns actual EAGAIN, no lingering read waiter. */
 pb_init(m,PB_READ);m->flags=PB_READ_NONBLOCK;handle(0,m);assert(!pb_recv(thread[1],m,0)&&m->op==PB_ACK&&m->status==EAGAIN&&!connections[0].waiting);
 /* Already queued work is still delivered, never replaced by a fake EAGAIN. */
 event_init(m,BR_NOOP);assert(!to_thread(0,m));assert(!pb_recv(control[1],m,0));
 pb_init(m,PB_READ);m->flags=PB_READ_NONBLOCK;handle(0,m);assert(!pb_recv(thread[1],m,0)&&m->op==PB_EVENT&&m->event==BR_NOOP&&!connections[0].waiting);
 pb_init(m,PB_READ);m->flags=2;handle(0,m);assert(!pb_recv(thread[1],m,0)&&m->op==PB_ACK&&m->status==EINVAL&&!connections[0].waiting);
 free(m);close(control[0]);close(control[1]);close(thread[0]);close(thread[1]);assert(!queued);
 puts("PRIVATE_BINDER_POLL_UNIT_OK thread_owned_work_rearms_control_fd=yes no_duplicate_hint=yes drain_to_idle=yes nonblocking_empty_EAGAIN=yes nonblocking_real_work_delivered=yes unknown_read_flags_rejected=yes no_foreign_nonlooper_or_sync_reply_readiness=yes actual_production_broker=yes unit_fixture_only=yes");return 0;
}
