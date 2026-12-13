/* Exercise the production preload's explicit HIDL no-service endpoint inside
 * the pinned Android 15 runtime. No HIDL objects are registered or served. */
#define _GNU_SOURCE 1
#include <assert.h>
#include <errno.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <linux/android/binder.h>
#include <poll.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

struct wait_case { int fd,result,error; };
static void *blocking_read(void *opaque){
 struct wait_case *test=opaque;uint32_t event=0;struct binder_write_read b={0};
 b.read_size=sizeof(event);b.read_buffer=(binder_uintptr_t)(uintptr_t)&event;
 test->result=ioctl(test->fd,BINDER_WRITE_READ,&b);test->error=errno;return NULL;
}
static void send_transaction(int fd,int oneway){
 unsigned char bytes[4+sizeof(struct binder_transaction_data)];uint32_t cmd=BC_TRANSACTION;
 struct binder_transaction_data tx={0};tx.code=0x564d0002u;tx.flags=oneway?TF_ONE_WAY:0;
 memcpy(bytes,&cmd,4);memcpy(bytes+4,&tx,sizeof(tx));
 struct binder_write_read b={0};b.write_size=sizeof(bytes);b.write_buffer=(binder_uintptr_t)(uintptr_t)bytes;
 assert(ioctl(fd,BINDER_WRITE_READ,&b)==0&&b.write_consumed==sizeof(bytes));
}
static void read_reply(int fd,int oneway){
 uint32_t events[4]={0};struct binder_write_read b={0};b.read_size=sizeof(events);b.read_buffer=(binder_uintptr_t)(uintptr_t)events;
 assert(ioctl(fd,BINDER_WRITE_READ,&b)==0);
 assert(b.read_consumed==(oneway?1u:2u)*sizeof(uint32_t));
 assert(events[0]==BR_TRANSACTION_COMPLETE);
 if(!oneway)assert(events[1]==BR_DEAD_REPLY);
}
static void *different_thread_reply(void *opaque){
 int fd=*(int*)opaque;send_transaction(fd,1);read_reply(fd,1);return NULL;
}
struct concurrent_case {int fd,index;};
static void *concurrent_replies(void *opaque){
 struct concurrent_case *c=opaque;
 for(int i=0;i<64;i++){int oneway=(i+c->index)%2;send_transaction(c->fd,oneway);usleep(50);read_reply(c->fd,oneway);}
 return NULL;
}
static void *abandon_looper_and_reply(void *opaque){
 int fd=*(int*)opaque;uint32_t cmd=BC_ENTER_LOOPER;struct binder_write_read b={0};
 b.write_size=4;b.write_buffer=(binder_uintptr_t)(uintptr_t)&cmd;
 assert(ioctl(fd,BINDER_WRITE_READ,&b)==0);send_transaction(fd,0);
 /* TLS destruction must release the looper slot and its unread events. */
 return NULL;
}
static void check_thread_queues(int fd){
 pthread_t other;send_transaction(fd,0);
 assert(!pthread_create(&other,NULL,different_thread_reply,&fd));assert(!pthread_join(other,NULL));
 read_reply(fd,0);
 pthread_t workers[8];struct concurrent_case cases[8];
 for(int i=0;i<8;i++){cases[i]=(struct concurrent_case){fd,i};assert(!pthread_create(&workers[i],NULL,concurrent_replies,&cases[i]));}
 for(int i=0;i<8;i++)assert(!pthread_join(workers[i],NULL));
 uint32_t max=0;assert(ioctl(fd,BINDER_SET_MAX_THREADS,&max)==0);
 struct pollfd ready={fd,POLLIN,0};
 for(int i=0;i<96;i++){
  assert(!pthread_create(&other,NULL,abandon_looper_and_reply,&fd));assert(!pthread_join(other,NULL));
  assert(poll(&ready,1,0)==0);
 }
 send_transaction(fd,0);assert(ioctl(fd,BINDER_THREAD_EXIT,0)==0);assert(poll(&ready,1,0)==0);
 puts("HIDL_THREAD_REPLY_ISOLATION_OK workers=8 transactions=512 looper_tls_cleanup=96 thread_exit_discards_pending=yes");
}
static void check_queue_limits(int fd){
 for(int i=0;i<128;i++)send_transaction(fd,0);
 unsigned char commands[4+sizeof(struct binder_transaction_data)]={0};uint32_t cmd=BC_TRANSACTION;
 memcpy(commands,&cmd,4);struct binder_write_read b={0};b.write_size=sizeof(commands);b.write_buffer=(binder_uintptr_t)(uintptr_t)commands;
 errno=0;assert(ioctl(fd,BINDER_WRITE_READ,&b)==-1&&errno==ENOBUFS&&b.write_consumed==0);
 uint32_t events[256];memset(&b,0,sizeof(b));b.read_size=sizeof(events);b.read_buffer=(binder_uintptr_t)(uintptr_t)events;
 assert(ioctl(fd,BINDER_WRITE_READ,&b)==0&&b.read_consumed==sizeof(events));
 for(int i=0;i<256;i+=2)assert(events[i]==BR_TRANSACTION_COMPLETE&&events[i+1]==BR_DEAD_REPLY);
 /* Already-consumed input must not be executed a second time. */
 memset(&b,0,sizeof(b));b.write_size=sizeof(commands);b.write_consumed=sizeof(commands);b.write_buffer=(binder_uintptr_t)(uintptr_t)commands;
 assert(ioctl(fd,BINDER_WRITE_READ,&b)==0);struct pollfd ready={fd,POLLIN,0};assert(poll(&ready,1,0)==0);
 b.write_consumed=b.write_size+1;errno=0;assert(ioctl(fd,BINDER_WRITE_READ,&b)==-1&&errno==EINVAL);
 memset(&b,0,sizeof(b));b.write_size=3;b.write_buffer=(binder_uintptr_t)(uintptr_t)commands;
 errno=0;assert(ioctl(fd,BINDER_WRITE_READ,&b)==-1&&errno==EINVAL&&b.write_consumed==0);
 b.write_size=sizeof(commands)-1;errno=0;assert(ioctl(fd,BINDER_WRITE_READ,&b)==-1&&errno==EINVAL&&b.write_consumed==0);
 /* Valid prefix is consumed exactly once, unsupported suffix remains unconsumed. */
 uint32_t mixed[2]={BC_ENTER_LOOPER,BC_FREE_BUFFER};memset(&b,0,sizeof(b));
 unsigned char bytes[8+sizeof(binder_uintptr_t)]={0};memcpy(bytes,mixed,8);
 b.write_size=sizeof(bytes);b.write_buffer=(binder_uintptr_t)(uintptr_t)bytes;
 errno=0;assert(ioctl(fd,BINDER_WRITE_READ,&b)==-1&&errno==ENOTSUP&&b.write_consumed==4);
 errno=0;assert(ioctl(fd,BINDER_WRITE_READ,&b)==-1&&errno==ENOTSUP&&b.write_consumed==4);
 assert(ioctl(fd,BINDER_THREAD_EXIT,0)==0);
 puts("HIDL_QUEUE_BOUNDARIES_OK full=ENOBUFS partial_write=preserved malformed=EINVAL replay=not-duplicated");
}
struct original_hidl_calls {void *(*self)(void);void (*flush)(void *);};
static void *original_hidl_thread(void *opaque){
 struct original_hidl_calls *calls=opaque;void *state=calls->self();assert(state);calls->flush(state);return NULL;
}
static void check_original_libhidlbase(void){
 void *lib=dlopen("libhidlbase.so",RTLD_NOW|RTLD_LOCAL);
 if(!lib){fprintf(stderr,"HIDL_ORIGINAL_LIBRARY_LOAD_FAILED %s\n",dlerror());assert(lib);}
 struct original_hidl_calls calls={0};
 /* Exported no-argument member functions on the pinned original ELF. No C++
  * object layout, Parcel layout, fake vtable, or refcount ABI is recreated. */
 calls.self=(void *(*)(void))dlsym(lib,"_ZN7android8hardware14IPCThreadState4selfEv");
 calls.flush=(void (*)(void *))dlsym(lib,"_ZN7android8hardware14IPCThreadState13flushCommandsEv");
 assert(calls.self&&calls.flush);void *state=calls.self();assert(state);calls.flush(state);
 for(int i=0;i<32;i++){pthread_t t;assert(!pthread_create(&t,NULL,original_hidl_thread,&calls));assert(!pthread_join(t,NULL));}
 /* ProcessState is a library singleton; keep its DSO loaded to process exit. */
 puts("HIDL_ORIGINAL_LIBHIDLBASE_INIT_OK original_elf=yes ipc_thread_state=yes flush=yes thread_exit=32");
}
int main(void){
 const char *power_paths[]={"/sys/power/state","/sys/power/wake_lock","/sys/power/wake_unlock","/sys//power/./wakeup_count","/sys/power/../power/state","/sys/class/wakeup","/sys/kernel/wakeup_reasons/last_resume_reason"};
 for(unsigned i=0;i<sizeof(power_paths)/sizeof(power_paths[0]);i++){
  errno=0;assert(open(power_paths[i],O_WRONLY|O_CLOEXEC)==-1&&errno==EACCES);
  errno=0;assert(open(power_paths[i],O_RDONLY|O_CLOEXEC)==-1&&errno==EACCES);
 }
 puts("GUEST_HOST_POWER_API_GUARD_OK logical_paths=7 read_write=EACCES no_sysfs_write=yes");

 int fd=open("/dev/hwbinder",O_RDWR|O_CLOEXEC);assert(fd>=0);
 struct binder_version version={0};assert(ioctl(fd,BINDER_VERSION,&version)==0);
 assert(version.protocol_version==BINDER_CURRENT_PROTOCOL_VERSION);
 uint32_t max_threads=8;assert(ioctl(fd,BINDER_SET_MAX_THREADS,&max_threads)==0);
 uint32_t too_many_threads=65;errno=0;assert(ioctl(fd,BINDER_SET_MAX_THREADS,&too_many_threads)==-1&&errno==EINVAL);
 struct binder_write_read b={0};uint32_t loopers[2]={BC_ENTER_LOOPER,BC_EXIT_LOOPER};
 b.write_size=sizeof(loopers);b.write_buffer=(binder_uintptr_t)(uintptr_t)loopers;
 assert(ioctl(fd,BINDER_WRITE_READ,&b)==0&&b.write_consumed==sizeof(loopers));
 assert(ioctl(fd,BINDER_THREAD_EXIT,0)==0);

 /* Negative anonymous-mmap FDs must never alias unused HIDL slots. */
 void *large=mmap(NULL,32u*1024u*1024u,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
 assert(large!=MAP_FAILED);assert(munmap(large,32u*1024u*1024u)==0);
 void *mapping=mmap(NULL,1024u*1024u,PROT_READ,MAP_PRIVATE,fd,0);assert(mapping!=MAP_FAILED);
 assert(munmap(mapping,1024u*1024u)==0);
 errno=0;mapping=mmap(NULL,17u*1024u*1024u,PROT_READ,MAP_PRIVATE,fd,0);
 assert(mapping==MAP_FAILED&&errno==EINVAL);

 unsigned char commands[4+sizeof(struct binder_transaction_data)];uint32_t command=BC_TRANSACTION;
 struct binder_transaction_data tx={0};tx.target.handle=0;tx.code=0x564d0001u;
 memcpy(commands,&command,sizeof(command));memcpy(commands+4,&tx,sizeof(tx));
 memset(&b,0,sizeof(b));b.write_size=sizeof(commands);b.write_buffer=(binder_uintptr_t)(uintptr_t)commands;
 int transaction_result=ioctl(fd,BINDER_WRITE_READ,&b);if(transaction_result||b.write_consumed!=sizeof(commands)){fprintf(stderr,"HIDL_PROBE_WRITE_RESULT ret=%d errno=%d consumed=%llu expected=%zu read_consumed=%llu\n",transaction_result,errno,(unsigned long long)b.write_consumed,sizeof(commands),(unsigned long long)b.read_consumed);return 41;}
 struct pollfd ready={fd,POLLIN,0};assert(poll(&ready,1,0)==1&&(ready.revents&POLLIN));
 uint32_t events[4]={0};memset(&b,0,sizeof(b));b.read_size=1;b.read_buffer=(binder_uintptr_t)(uintptr_t)events;
 errno=0;assert(ioctl(fd,BINDER_WRITE_READ,&b)==-1&&errno==ENOSPC&&b.read_consumed==0);
 assert(poll(&ready,1,0)==1);
 memset(&b,0,sizeof(b));b.read_size=sizeof(events);b.read_buffer=(binder_uintptr_t)(uintptr_t)events;
 assert(ioctl(fd,BINDER_WRITE_READ,&b)==0&&b.read_consumed==2*sizeof(uint32_t));
 assert(events[0]==BR_TRANSACTION_COMPLETE&&events[1]==BR_DEAD_REPLY);
 assert(poll(&ready,1,0)==0);

 tx.flags=TF_ONE_WAY;memcpy(commands+4,&tx,sizeof(tx));memset(&b,0,sizeof(b));
 b.write_size=sizeof(commands);b.write_buffer=(binder_uintptr_t)(uintptr_t)commands;
 b.read_size=sizeof(events);b.read_buffer=(binder_uintptr_t)(uintptr_t)events;
 assert(ioctl(fd,BINDER_WRITE_READ,&b)==0&&b.write_consumed==sizeof(commands));
 assert(b.read_consumed==sizeof(uint32_t)&&events[0]==BR_TRANSACTION_COMPLETE);

 uint32_t unknown_ioctl=_IO('b',99);errno=0;assert(ioctl(fd,unknown_ioctl,0)==-1&&errno==ENOTSUP);
 unsigned char unsupported[sizeof(uint32_t)+sizeof(binder_uintptr_t)]={0};
 uint32_t unknown_command=BC_FREE_BUFFER;memcpy(unsupported,&unknown_command,sizeof(unknown_command));memset(&b,0,sizeof(b));
 b.write_size=sizeof(unsupported);b.write_buffer=(binder_uintptr_t)(uintptr_t)unsupported;
 errno=0;assert(ioctl(fd,BINDER_WRITE_READ,&b)==-1&&errno==ENOTSUP);
 assert(b.write_consumed==0);
 check_thread_queues(fd);check_queue_limits(fd);
 close(fd);

 int blocked=open("/dev/vndbinder",O_RDWR|O_CLOEXEC);assert(blocked>=0);
 struct wait_case test={.fd=blocked,.result=0,.error=0};pthread_t thread;assert(!pthread_create(&thread,NULL,blocking_read,&test));
 usleep(100000);assert(close(blocked)==0);assert(!pthread_join(thread,NULL));
 assert(test.result==-1&&test.error==EBADF);
 check_original_libhidlbase();
 puts("HIDL_NO_SERVICE_ENDPOINT_OK version=pinned-protocol transaction=BR_DEAD_REPLY oneway=transaction-complete blocking-read=wait-close=wake unsupported=ENOTSUP negative-fd-mmap=ordinary");
 return 0;
}
