/* Original Keal-VM full-framework bootstrap adapter, exec child ONLY.
 * Cooperative path/property compatibility, NOT a hostile-native-code sandbox.
 * No fake kernel UID/capability. installd has a logged single-UID logical
 * owner profile; it is NOT multi-UID isolation. Host Binder is never opened.
 */
#define _GNU_SOURCE 1
#include <jni.h>
#include <android/dlext.h>
#include <android/binder_ibinder.h>
#include <android/binder_parcel.h>
#include <android/binder_status.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <limits.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <stddef.h>
#include <sys/sysmacros.h>
#include <sys/epoll.h>
#include <sys/inotify.h>
#include <sys/syscall.h>
#include <time.h>
#include <sys/system_properties.h>
#include <unistd.h>
#include <dirent.h>
#include <unwind.h>
#include "guest_property_store.h"
#include "private_binder.h"
#include "guest_ashmem_compat.h"
#include "guest_property_service.h"
#include "guest_input_wake_capability.h"

/* Property/path hooks can be reached before libc publishes environ. Read only
 * this process's original exec environment with raw syscalls in that interval;
 * never fall back to a host path or host property because getenv is early. */
static char original_environment[65536];
static int original_environment_loaded;
static const char *boot_env(const char *key) {
    const char *value=getenv(key);if(value)return value;
    if(!original_environment_loaded) {
        original_environment_loaded=1;
        int fd=(int)syscall(SYS_openat,AT_FDCWD,"/proc/self/environ",O_RDONLY|O_CLOEXEC,0);
        if(fd>=0) {
            size_t used=0;
            while(used+1<sizeof(original_environment)) {
                long n=syscall(SYS_read,fd,original_environment+used,sizeof(original_environment)-used-1);
                if(n<=0)break;used+=(size_t)n;
            }
            original_environment[used]=0;(void)syscall(SYS_close,fd);
        }
    }
    size_t n=strlen(key);
    for(const char *p=original_environment;*p && p<original_environment+sizeof(original_environment);p+=strlen(p)+1)
        if(!strncmp(p,key,n)&&p[n]=='=')return p+n+1;
    return NULL;
}

const char *guest_boot_environment(const char *name) { return boot_env(name); }

static guest_property_store props;
/* ABI layout verified against the pinned official bionic prop_info header.
 * Private immutable records permit bionic helpers that read records internally
 * without going through an interposed callback. They are NOT a shared area. */
typedef struct { _Atomic uint32_t serial; char payload[92]; char name[]; } boot_record;
_Static_assert(sizeof(boot_record)==96,"Pinned Android 15 property record ABI");
static boot_record **records;

static pthread_once_t property_once = PTHREAD_ONCE_INIT;
static _Thread_local int loading_properties;
static int property_ready;
static int live_properties;
static int prefix(const char *p, const char *root) {
    if(!p || !root)return 0;
    size_t n=strlen(root);
    if(!n || n>=PATH_MAX)return 0;
    if(!strcmp(p,root))return 1;
    char child[PATH_MAX+1];memcpy(child,root,n);child[n]='/';child[n+1]=0;
    return !strncmp(p,child,n+1);
}
static void stop_message(const char *message, int code) {
    (void)write(STDERR_FILENO, message, strlen(message));
    _exit(code);
}
/* Bounded parsing lives in no_std Rust; this adapter only supplies the
 * actual C-string length and translates no policy or namespace semantics. */
extern int keal_vm_normalize_path(const char *,size_t,char *,size_t);
static int normalize(const char *p,char *out,size_t cap){
    if(!p||!out){errno=EINVAL;return -1;}
    size_t n=strnlen(p,PATH_MAX+1);
    if(n>PATH_MAX){errno=ENAMETOOLONG;return -1;}
    return keal_vm_normalize_path(p,n,out,cap);
}

struct binder_trace { unsigned frames; };
static _Unwind_Reason_Code binder_trace_frame(struct _Unwind_Context *frame,void *opaque){
    struct binder_trace *trace=opaque;
    if(trace->frames>=20)return _URC_END_OF_STACK;
    uintptr_t pc=_Unwind_GetIP(frame);
    if(!pc)return _URC_END_OF_STACK;
    --pc;
    Dl_info info={0};
    if(dladdr((void*)pc,&info)&&info.dli_fbase){
        const char *image=info.dli_fname?strrchr(info.dli_fname,'/'):NULL;
        image=image?image+1:info.dli_fname;
        fprintf(stderr,"GUEST_BINDER_DOMAIN_FRAME frame=%u image=%s offset=0x%lx symbol=%s\n",
                trace->frames,image?image:"?",(unsigned long)(pc-(uintptr_t)info.dli_fbase),
                info.dli_sname?info.dli_sname:"?");
    }
    trace->frames++;
    return _URC_NO_REASON;
}
static void report_binder_domain_unavailable(const char *path,unsigned domain){
    static _Atomic unsigned reported;
    if(atomic_fetch_or(&reported,domain)&domain)return;
    fprintf(stderr,"GUEST_BINDER_DOMAIN_UNAVAILABLE path=%s errno=%d host_binder=no\n",path,ENODEV);
    struct binder_trace trace={0};
    _Unwind_Backtrace(binder_trace_frame,&trace);
    fflush(stderr);
}
#include "guest_host_battery.h"

/* ---------------------------------------------------------------------------
 * Kernel-suspend capability view for the ORIGINAL input reader only.
 *
 * Evidence (disassembly of the pinned image, not a guess):
 *   redroid15/fullroot/system/lib64/libinputreader.so
 *   _ZN7android8EventHubC2Ev @ 0x82934 .. 0x82e14
 *     0x829c8  bl cap_get_proc
 *     0x829e4  bl cap_get_flag(cap, 36, 0, &v)   ; CAP_BLOCK_SUSPEND, EFFECTIVE
 *     0x829f8  b.ne 0x82c64                       ; v != 1
 *     0x82c64  __android_log_assert("!canBlockSuspend", "EventHub",
 *                                   "Input must be able to block suspend ...")
 *   There is no fallback branch, so an ordinary app UID (CapEff=0) always
 *   aborts here. The constructor then registers its wake pipe and /dev/input
 *   with epoll_ctl(EPOLLIN|EPOLLWAKEUP).
 *
 * A host app cannot hold CAP_BLOCK_SUSPEND and this adapter does not touch the
 * kernel credential. Instead it answers that one ORIGINAL capability query
 * from a measured kernel fact: whether this very process may already use
 * EPOLLWAKEUP on a real epoll instance (real epoll fd, real pipe, real
 * epoll_ctl). The answer is measured once and cached per process.
 *
 * Fail-closed scope:
 *   - only the real CAP_BLOCK_SUSPEND (36) query, only for the EFFECTIVE and
 *     PERMITTED sets, only when the original libcap already answered CLEAR;
 *   - only when the immediate caller is the ORIGINAL EventHub constructor in
 *     libinputreader.so (image name plus the pinned offset range, or its
 *     exported symbol). A look-alike caller cannot match;
 *   - only when the measured kernel probe actually succeeded. If the kernel
 *     refuses EPOLLWAKEUP the real CLEAR answer is returned unchanged, the
 *     original assertion still fires, and no capability is invented;
 *   - the cap_t itself is still allocated and owned by the original libcap and
 *     every other cap_get_flag/cap_get_proc request is delegated untouched.
 * This is a per-process capability VIEW, not a kernel capability grant, not a
 * UID change, and not a permission grant. Reported as such below.
 * ------------------------------------------------------------------------- */
static _Atomic int wake_capability_probe=-1;
static _Atomic int wake_capability_reported;

/* 1 = the kernel accepted EPOLLWAKEUP for this process on a real epoll fd,
 * 0 = the kernel refused it, -1 = the probe itself could not run. */
static int wake_capability_measured(void) {
    int cached=atomic_load(&wake_capability_probe);
    if(cached>=0)return cached;
    int measured=-1;
    int epoll_fd=epoll_create1(EPOLL_CLOEXEC);
    if(epoll_fd>=0){
        int pipe_fds[2]={-1,-1};
        if(!pipe2(pipe_fds,O_CLOEXEC|O_NONBLOCK)){
            struct epoll_event event;memset(&event,0,sizeof(event));
            event.events=EPOLLIN|EPOLLWAKEUP;event.data.fd=pipe_fds[0];
            measured=epoll_ctl(epoll_fd,EPOLL_CTL_ADD,pipe_fds[0],&event)==0?1:0;
            close(pipe_fds[0]);close(pipe_fds[1]);
        }
        close(epoll_fd);
    }
    int expected=-1;
    atomic_compare_exchange_strong(&wake_capability_probe,&expected,measured);
    return atomic_load(&wake_capability_probe);
}

struct wake_caller_state { int matched; unsigned skipped; };
static _Unwind_Reason_Code wake_caller_frame(struct _Unwind_Context *frame,void *opaque){
    struct wake_caller_state *state=opaque;
    uintptr_t pc=_Unwind_GetIP(frame);
    if(!pc)return _URC_END_OF_STACK;
    --pc;
    Dl_info info={0};
    if(!dladdr((void*)pc,&info)||!info.dli_fbase||!info.dli_fname){
        if(++state->skipped>4)return _URC_END_OF_STACK;
        return _URC_NO_REASON;
    }
    const char *image=strrchr(info.dli_fname,'/');
    image=image?image+1:info.dli_fname;
    /* Skip this adapter's own frames; the first foreign frame must be the
     * original constructor itself. */
    if(!strcmp(image,"libguestboot.so")){
        if(++state->skipped>4)return _URC_END_OF_STACK;
        return _URC_NO_REASON;
    }
    unsigned long offset=(unsigned long)(pc-(uintptr_t)info.dli_fbase);
    int original_image=!strcmp(image,"libinputreader.so");
    int original_symbol=info.dli_sname&&!strcmp(info.dli_sname,"_ZN7android8EventHubC2Ev");
    int original_range=original_image&&offset>=0x82934UL&&offset<0x82e14UL;
    if(original_image&&(original_symbol||original_range))state->matched=1;
    return _URC_END_OF_STACK;
}

/* Real libcap answers first; the adaptation only replaces a CLEAR result for
 * the one original query and only when every gate above holds. */
/* Resolve the genuine libcap entry point. RTLD_NEXT alone is not reliable
 * here: the guest linker may resolve our own PLT caller inside another link map,
 * in which case RTLD_NEXT starts from the wrong object. Fall back to the
 * already-loaded libcap image by name (RTLD_NOLOAD first, so no second copy is
 * introduced), and only then to a real load. The cap_t layout is a public
 * constant, so either image answers the same query. */
static void *cap_library_handle;
static void *cap_real_get_flag(void) {
    void *symbol=dlsym(RTLD_NEXT,"cap_get_flag");
    if(symbol)return symbol;
    if(!cap_library_handle)cap_library_handle=dlopen("libcap.so",RTLD_NOW|RTLD_NOLOAD);
    if(!cap_library_handle)cap_library_handle=dlopen("libcap.so",RTLD_NOW|RTLD_LOCAL);
    if(!cap_library_handle)return NULL;
    return dlsym(cap_library_handle,"cap_get_flag");
}
int cap_get_flag(void *cap,int cap_value,int flag,int *value) {
    int (*real)(void*,int,int,int*)=cap_real_get_flag();
    if(!real){
        static _Atomic int unresolved_reported;
        if(!atomic_exchange(&unresolved_reported,1)){
            fprintf(stderr,"GUEST_INPUT_WAKE_CAPABILITY resolution=unresolved symbol=cap_get_flag action=delegate_failed errno=%d capability_grant=no desktop_verified=no\n",ENOSYS);
            fflush(stderr);
        }
        errno=ENOSYS;return -1;
    }
    int rc=real(cap,cap_value,flag,value);
    if(rc||!value)return rc;
    /* Cheap rejection before any unwinding or probing. */
    if(*value==KEAL_VM_CAP_SET)return rc;
    if(cap_value!=KEAL_VM_CAP_BLOCK_SUSPEND)return rc;
    if(flag!=KEAL_VM_CAP_EFFECTIVE&&flag!=KEAL_VM_CAP_PERMITTED)return rc;
    if(!boot_env("KEAL_VM_GUEST_ROOT"))return rc;
    struct wake_caller_state state={0,0};
    _Unwind_Backtrace(wake_caller_frame,&state);
    int measured=state.matched?wake_capability_measured():-1;
    if(!keal_vm_input_wake_adapt(cap_value,flag,*value,state.matched,measured)){
        /* The caller WAS the original constructor but the kernel refused the
         * wake capability: report the real CLEAR answer so the original
         * assertion still fires instead of silently inventing a grant. */
        if(state.matched&&!atomic_exchange(&wake_capability_reported,1)){
            fprintf(stderr,"GUEST_INPUT_WAKE_CAPABILITY decision=deny cap=CAP_BLOCK_SUSPEND(36) measured_EPOLLWAKEUP=%d reason=kernel_refused_EPOLLWAKEUP original_assertion_preserved=yes capability_grant=no UID_change=no desktop_verified=no\n",measured);
            fflush(stderr);
        }
        return rc;
    }
    *value=KEAL_VM_CAP_SET;
    if(!atomic_exchange(&wake_capability_reported,1)){
        fprintf(stderr,"GUEST_INPUT_WAKE_CAPABILITY decision=adapt cap=CAP_BLOCK_SUSPEND(36) sets=effective,permitted measured_EPOLLWAKEUP=1 source=real_kernel_probe caller=original_EventHubC2Ev image=libinputreader.so offset_range=0x82934-0x82e14 capability_grant=no kernel_credential_unchanged=yes UID_change=no other_queries_delegated=yes desktop_verified=no\n");
        fflush(stderr);
    }
    return rc;
}
/* A normalized absolute path is mapped exactly once. Physical bootstrap roots,
 * installed executable libraries and private capture files must stay physical. */
static const char *mapped(const char *path, char out[PATH_MAX]) {
    if (!path || path[0] != '/') return path;
    char clean[PATH_MAX]; if (normalize(path,clean,sizeof(clean))) return NULL;
    int host_battery=host_battery_map(clean,out);if(host_battery)return host_battery>0?out:NULL;
    /* Cooperative API guard, not a syscall sandbox. Never pass logical power
     * control paths through to the host, even if future host policy permits
     * them. Missing power support is an error, not a fake sysfs file. */
    if(prefix(clean,"/sys/power")||prefix(clean,"/sys/class/wakeup")||
       prefix(clean,"/sys/kernel/wakeup_reasons")){
        static _Atomic int logged;
        if(!atomic_exchange(&logged,1)){
            fprintf(stderr,"GUEST_HOST_POWER_SYSFS_REFUSED path=%s errno=%d capability=unsupported host_access=no\n",clean,EACCES);
            fflush(stderr);
        }
        errno=EACCES;return NULL;
    }
    const char *root = boot_env("KEAL_VM_GUEST_ROOT");
    const char *real = boot_env("KEAL_VM_GUEST_ROOT_REAL");
    if (!root || !*root) stop_message("GUEST_BOOT_ERROR missing private root\n",121);
    if (prefix(clean,root) || prefix(clean,real) ||
        prefix(clean,boot_env("KEAL_VM_NATIVE_DIR")) || prefix(clean,boot_env("KEAL_VM_NATIVE_DIR_REAL")) ||
        prefix(clean,boot_env("KEAL_VM_BOOT_LOG_DIR"))) {
        snprintf(out,PATH_MAX,"%s",clean); return out;
    }
    unsigned domain=!strcmp(clean,"/dev/hwbinder")?1u:!strcmp(clean,"/dev/vndbinder")?2u:0u;
    if(domain){
        report_binder_domain_unavailable(clean,domain);
        errno=ENODEV;
        return NULL;
    }
    if (!strcmp(clean,"/dev/binder")) {
        fprintf(stderr,"GUEST_BOOT_HOST_DEVICE_REFUSED path=%s\n",clean);fflush(stderr);
        stop_message("GUEST_BOOT_IPC_BLOCKED host Binder device access refused\n",122);
    }
    if (prefix(clean,"/dev/binderfs")) {
        errno=ENOENT;
        return NULL;
    }
    const char *trees[] = {"/system","/system_ext","/product","/vendor","/odm","/apex","/data","/dev","/etc","/ipc",NULL};
    int map = 0;
    for (int i=0;trees[i];i++) if (prefix(clean,trees[i])) map=1;
    if (!strcmp(clean,"/dev/null") || !strcmp(clean,"/dev/zero") ||
        !strcmp(clean,"/dev/random") || !strcmp(clean,"/dev/urandom") ||
        !strcmp(clean,"/dev/ashmem")) map=0;
    /* Original libcutils falls back to the standard ashmem path. open_impl
     * handles it with the session's ordinary-file allocator. */
    if (map) {
        const char *alias = prefix(clean,"/product") ? "/system/product" : prefix(clean,"/system_ext") ? "/system/system_ext" : prefix(clean,"/etc") ? "/system/etc" : NULL;
        const char *tail = alias ? clean + (prefix(clean,"/product") ? 8 : prefix(clean,"/system_ext") ? 11 : 4) : clean;
        if (snprintf(out,PATH_MAX,"%s%s%s",root,alias?alias:"",tail)>=PATH_MAX) { errno=ENAMETOOLONG;return NULL; }
    } else snprintf(out,PATH_MAX,"%s",clean);
    return out;
}
/* Cooperative Unix pathname endpoints must refer to the same private file
 * namespace as open/chmod/unlink. No abstract-name rewrite (private Binder
 * transport depends on byte-exact abstract addresses). No network proxy.
 * Reject paths that no longer fit sockaddr_un instead of truncating or
 * passing the original logical address to the host. Returned peer/socket
 * pathname strings are still kernel physical names; not a full namespace. */
static int map_socket_address(const struct sockaddr *address,socklen_t length,
        struct sockaddr_un *storage,const struct sockaddr **result,socklen_t *result_length){
    *result=address;*result_length=length;
    if(!address||length<sizeof(sa_family_t))return 0;
    sa_family_t family;memcpy(&family,address,sizeof(family));
    if(family!=AF_UNIX)return 0;
    if(length>sizeof(struct sockaddr_un)){errno=EINVAL;return -1;}
    const size_t offset=offsetof(struct sockaddr_un,sun_path);
    if(length<=offset)return 0;
    const char *name=(const char*)address+offset;size_t available=length-offset;
    if(!name[0]||name[0]!='/')return 0;
    char logical[sizeof(storage->sun_path)+1];size_t size=strnlen(name,available);
    memcpy(logical,name,size);logical[size]=0;
    char physical[PATH_MAX];const char *mapped_name=mapped(logical,physical);if(!mapped_name)return -1;
    size_t mapped_size=strlen(mapped_name);
    if(mapped_size>=sizeof(storage->sun_path)){errno=ENAMETOOLONG;return -1;}
    memset(storage,0,sizeof(*storage));storage->sun_family=AF_UNIX;
    memcpy(storage->sun_path,mapped_name,mapped_size+1);
    *result=(const struct sockaddr*)storage;*result_length=(socklen_t)(offset+mapped_size+1);return 0;
}
int bind(int fd,const struct sockaddr *address,socklen_t length){
    struct sockaddr_un storage;const struct sockaddr *target;socklen_t size;
    if(map_socket_address(address,length,&storage,&target,&size))return -1;
    int (*real)(int,const struct sockaddr*,socklen_t)=dlsym(RTLD_NEXT,"bind");
    if(!real){errno=ENOSYS;return -1;}return real(fd,target,size);
}
int connect(int fd,const struct sockaddr *address,socklen_t length){
    struct sockaddr_un storage;const struct sockaddr *target;socklen_t size;
    if(map_socket_address(address,length,&storage,&target,&size))return -1;
    int (*real)(int,const struct sockaddr*,socklen_t)=dlsym(RTLD_NEXT,"connect");
    if(!real){errno=ENOSYS;return -1;}return real(fd,target,size);
}
ssize_t sendto(int fd,const void *buffer,size_t count,int flags,const struct sockaddr *address,socklen_t length){
    struct sockaddr_un storage;const struct sockaddr *target;socklen_t size;
    if(map_socket_address(address,length,&storage,&target,&size))return -1;
    ssize_t (*real)(int,const void*,size_t,int,const struct sockaddr*,socklen_t)=dlsym(RTLD_NEXT,"sendto");
    if(!real){errno=ENOSYS;return -1;}return real(fd,buffer,count,flags,target,size);
}
ssize_t sendmsg(int fd,const struct msghdr *message,int flags){
    ssize_t (*real)(int,const struct msghdr*,int)=dlsym(RTLD_NEXT,"sendmsg");
    if(!real){errno=ENOSYS;return -1;}
    if(!message||!message->msg_name)return real(fd,message,flags);
    struct sockaddr_un storage;const struct sockaddr *target;socklen_t size;
    if(map_socket_address(message->msg_name,message->msg_namelen,&storage,&target,&size))return -1;
    struct msghdr copy=*message;copy.msg_name=(void*)target;copy.msg_namelen=size;
    return real(fd,&copy,flags);
}
/* Reverse the existing cooperative Unix pathname mapping for the real
 * getsockname result. Original libcutils validates an inherited control fd by
 * comparing its name to /dev/socket/<name>; the kernel correctly stores our
 * physical private pathname. Only an exact map/unmap round trip is translated.
 * This changes address representation, never the fd, socket, identity, access
 * checks, or kernel return code. Abstract/unnamed/non-guest addresses are exact.
 * Use a distinct C identifier: the public NDK prototype has nonnull attributes,
 * but preserving the real syscall's EFAULT and zero-capacity behavior is needed.
 */
int boot_getsockname(int fd,struct sockaddr *address,socklen_t *length) __asm__("getsockname");
int boot_getsockname(int fd,struct sockaddr *address,socklen_t *length){
    int (*real)(int,struct sockaddr*,socklen_t*)=dlsym(RTLD_NEXT,"getsockname");
    if(!real){errno=ENOSYS;return -1;}
    if(!length||(!address&&*length))return real(fd,address,length);
    socklen_t capacity=*length;
    struct sockaddr_storage storage;memset(&storage,0,sizeof(storage));
    socklen_t actual=sizeof(storage);
    int result=real(fd,(struct sockaddr*)&storage,&actual);
    if(result)return result;
    if(actual>sizeof(storage))return real(fd,address,length);
    int saved_errno=errno;
    struct sockaddr_un logical;const void *value=&storage;
    const size_t offset=offsetof(struct sockaddr_un,sun_path);
    if(storage.ss_family==AF_UNIX&&actual>offset&&actual<=sizeof(struct sockaddr_un)){
        const struct sockaddr_un *unix_name=(const struct sockaddr_un*)&storage;
        size_t available=actual-offset;
        const char *end=memchr(unix_name->sun_path,0,available);
        const char *root=boot_env("KEAL_VM_GUEST_ROOT");
        if(unix_name->sun_path[0]&&end&&root&&*root&&prefix(unix_name->sun_path,root)){
            const char *relative=unix_name->sun_path+strlen(root);
            char verified[PATH_MAX];
            const char *roundtrip=*relative=='/'?mapped(relative,verified):NULL;
            if(roundtrip&&!strcmp(roundtrip,unix_name->sun_path)&&strlen(relative)<sizeof(logical.sun_path)){
                memset(&logical,0,sizeof(logical));logical.sun_family=AF_UNIX;
                size_t bytes=strlen(relative)+1;memcpy(logical.sun_path,relative,bytes);
                actual=(socklen_t)(offset+bytes);value=&logical;
                static _Atomic int logged;
                if(!atomic_exchange(&logged,1)){
                    fprintf(stderr,"GUEST_UNIX_GETSOCKNAME_REVERSE exact_private_path_roundtrip=yes real_kernel_fd_unchanged=yes no_UID_or_permission_override=yes\n");
                    fflush(stderr);
                }
            }
        }
    }
    size_t copied=capacity<actual?capacity:actual;
    if(copied)memcpy(address,value,copied);
    *length=actual;errno=saved_errno;return result;
}
#define NEXT(type, name) type name = (type)dlsym(RTLD_NEXT, #name)
static int open_impl(int dir, const char *path, int flags, mode_t mode) {
    if(((flags&O_ACCMODE)!=O_RDONLY||(flags&(O_CREAT|O_TRUNC|O_APPEND)))&&host_battery_mutation(dir,path))return -1;
    int private=private_binder_open(path,flags);if(private!=-2)return private;
    if (path && !strcmp(path,"/dev/ashmem")) {
        int memory_fd=guest_ashmem_open(flags);
        if(memory_fd!=-2)return memory_fd;
    }
    if(path && (!strcmp(path,"/dev/hwbinder") || !strcmp(path,"/dev/vndbinder"))) {
        report_binder_domain_unavailable(path,!strcmp(path,"/dev/hwbinder")?1u:2u);
        int hidl_fd=private_hidl_open(path,flags);
        if(hidl_fd!=-2)return hidl_fd;
    }
    char p[PATH_MAX];const char *q=mapped(path,p);if(!q)return -1;
    int (*f)(int,const char*,int,...)=dlsym(RTLD_NEXT,"openat");
    if(!f){errno=ENOSYS;return -1;}
    return f(dir,q,flags,mode);
}
static mode_t argument_mode(int flags,va_list ap) {
    return ((flags&O_CREAT) || ((flags&O_TMPFILE)==O_TMPFILE)) ? (mode_t)va_arg(ap,int) : 0;
}
int open(const char *p,int flags,...) { va_list ap;va_start(ap,flags);mode_t m=argument_mode(flags,ap);va_end(ap);return open_impl(AT_FDCWD,p,flags,m); }
int openat(int fd,const char *p,int flags,...) { va_list ap;va_start(ap,flags);mode_t m=argument_mode(flags,ap);va_end(ap);return open_impl(fd,p,flags,m); }
int boot_open64(const char*,int,...) __asm__("open64");
int boot_open64(const char *p,int f,...) { va_list a;va_start(a,f);mode_t m=argument_mode(f,a);va_end(a);return open_impl(AT_FDCWD,p,f,m); }
int boot_openat64(int,const char*,int,...) __asm__("openat64");
int boot_openat64(int fd,const char *p,int f,...) { va_list a;va_start(a,f);mode_t m=argument_mode(f,a);va_end(a);return open_impl(fd,p,f,m); }
int __open_2(const char *p,int flags) { return open_impl(AT_FDCWD,p,flags,0); }
int __openat_2(int fd,const char *p,int flags) { return open_impl(fd,p,flags,0); }

/* The guest has no kernel suspend device. Returning NULL here is not safe:
 * libandroid_servers' disableAutoSuspend() dereferences the returned
 * ISystemSuspend immediately. Provide a local NDK Binder implementation for
 * the guest-only suspend contract instead. It records logical wakelocks but
 * never opens host Binder, writes host power sysfs, or claims a kernel power
 * capability. This is a real in-process service object, not a NULL/fake-ready
 * result; all unrelated service-manager requests use the original function. */
static AIBinder_Class *guest_suspend_class;
static AIBinder_Class *guest_wakelock_class;
static AIBinder *guest_suspend_binder;
static pthread_once_t guest_suspend_once=PTHREAD_ONCE_INIT;

struct guest_string_capture { char *buffer; size_t capacity; };
static bool guest_string_alloc(void *opaque,int32_t length,char **out) {
    struct guest_string_capture *capture=(struct guest_string_capture *)opaque;
    if(length<0) { *out=NULL; return true; }
    if(!capture || !out || (size_t)length>capture->capacity) return false;
    *out=capture->buffer;return true;
}
static binder_status_t guest_status_ok(AParcel *out) {
    AStatus *status=AStatus_newOk();
    if(!status)return STATUS_NO_MEMORY;
    binder_status_t result=AParcel_writeStatusHeader(out,status);
    AStatus_delete(status);return result;
}
static binder_status_t guest_wakelock_transact(AIBinder *binder,transaction_code_t code,
                                                const AParcel *in,AParcel *out) {
    (void)binder;(void)in;
    if(code==1 || code==16777215u || code==16777214u) {
        binder_status_t result=guest_status_ok(out);if(result!=STATUS_OK)return result;
        if(code==16777215u)return AParcel_writeInt32(out,1);
        if(code==16777214u) {
            static const char hash[]="082a58c2505b703702f34ab8abcb1d1b5e890be4";
            return AParcel_writeString(out,hash,(int32_t)strlen(hash));
        }
        fprintf(stderr,"GUEST_SYSTEM_SUSPEND_WAKELOCK release=logical_noop\n");fflush(stderr);
        return STATUS_OK;
    }
    return STATUS_UNKNOWN_TRANSACTION;
}
static binder_status_t guest_suspend_transact(AIBinder *binder,transaction_code_t code,
                                               const AParcel *in,AParcel *out) {
    (void)binder;
    if(code==1u) {
        int8_t type=0;char name[256]={0};struct guest_string_capture capture={name,sizeof(name)};
        if(AParcel_readByte(in,&type)!=STATUS_OK ||
           AParcel_readString(in,&capture,guest_string_alloc)!=STATUS_OK) return STATUS_BAD_VALUE;
        AIBinder *wake=AIBinder_new(guest_wakelock_class,NULL);
        if(!wake)return STATUS_NO_MEMORY;
        binder_status_t result=guest_status_ok(out);
        if(result==STATUS_OK)result=AParcel_writeStrongBinder(out,wake);
        AIBinder_decStrong(wake);
        fprintf(stderr,"GUEST_SYSTEM_SUSPEND_BACKEND acquire type=%d name=%s local=yes host_power=no\n",
                (int)type,name);fflush(stderr);
        return result;
    }
    if(code==16777215u || code==16777214u) {
        binder_status_t result=guest_status_ok(out);if(result!=STATUS_OK)return result;
        if(code==16777215u)return AParcel_writeInt32(out,1);
        static const char hash[]="082a58c2505b703702f34ab8abcb1d1b5e890be4";
        return AParcel_writeString(out,hash,(int32_t)strlen(hash));
    }
    return STATUS_UNKNOWN_TRANSACTION;
}
static void *guest_binder_noop_create(void *args) { return args; }
static void guest_binder_noop_destroy(void *userdata) { (void)userdata; }
static void guest_suspend_init(void) {
    guest_wakelock_class=AIBinder_Class_define("android.system.suspend.IWakeLock",
                                                guest_binder_noop_create,guest_binder_noop_destroy,guest_wakelock_transact);
    guest_suspend_class=AIBinder_Class_define("android.system.suspend.ISystemSuspend",
                                                guest_binder_noop_create,guest_binder_noop_destroy,guest_suspend_transact);
    if(guest_wakelock_class && guest_suspend_class)
        guest_suspend_binder=AIBinder_new(guest_suspend_class,NULL);
    if(!guest_suspend_binder)
        fprintf(stderr,"GUEST_SYSTEM_SUSPEND_BACKEND_INIT failed\n");
    else
        fprintf(stderr,"GUEST_SYSTEM_SUSPEND_BACKEND_INIT local=yes host_binder=no kernel_power=no\n");
    fflush(stderr);
}
static AIBinder *guest_suspend_service(void) {
    pthread_once(&guest_suspend_once,guest_suspend_init);
    if(!guest_suspend_binder)return NULL;
    AIBinder_incStrong(guest_suspend_binder);return guest_suspend_binder;
}
struct AIBinder *AServiceManager_waitForService(const char *instance) {
    if(instance && !strcmp(instance,"android.system.suspend.ISystemSuspend/default") &&
       boot_env("KEAL_VM_BINDER_SOCKET")) {
        AIBinder *service=guest_suspend_service();
        if(service) {
            fprintf(stderr,"GUEST_SYSTEM_SUSPEND_SERVICE name=%s local=yes host_binder=no kernel_power=no\n",instance);
            fflush(stderr);return service;
        }
        errno=ENODEV;return NULL;
    }
    struct AIBinder *(*f)(const char *)=dlsym(RTLD_NEXT,"AServiceManager_waitForService");
    if(!f){errno=ENOSYS;return NULL;}
    return f(instance);
}
/* The generated suspend AIDL library owns class objects with these
 * descriptors. Our local class objects have distinct pointers, so libbinder_ndk
 * rejects association despite matching wire descriptors. Accept only a Binder
 * created with our exact local class and a matching requested descriptor;
 * delegate every other binder/class pair unchanged. */
static bool guest_local_class_matches(AIBinder *binder,
                                      const AIBinder_Class *requested,
                                      const AIBinder_Class *local) {
    if(!binder || !requested || !local || AIBinder_getClass(binder)!=local)
        return false;
    const char *requested_descriptor=AIBinder_Class_getDescriptor(requested);
    const char *local_descriptor=AIBinder_Class_getDescriptor(local);
    return requested_descriptor && local_descriptor &&
           !strcmp(requested_descriptor,local_descriptor);
}
bool AIBinder_associateClass(AIBinder *binder,const AIBinder_Class *clazz) {
    if(binder==guest_suspend_binder &&
       guest_local_class_matches(binder,clazz,guest_suspend_class)) {
        fprintf(stderr,"GUEST_SYSTEM_SUSPEND_CLASS_ASSOCIATION kind=service descriptor_match=yes local_class=yes\n");
        fflush(stderr);return true;
    }
    if(guest_local_class_matches(binder,clazz,guest_wakelock_class)) {
        fprintf(stderr,"GUEST_SYSTEM_SUSPEND_CLASS_ASSOCIATION kind=wakelock descriptor_match=yes local_class=yes\n");
        fflush(stderr);return true;
    }
    bool (*f)(AIBinder *,const AIBinder_Class *)=
        dlsym(RTLD_NEXT,"AIBinder_associateClass");
    if(!f)return false;
    return f(binder,clazz);
}
FILE *fopen(const char *path,const char *mode) {
    if(mode&&(strchr(mode,'w')||strchr(mode,'a')||strchr(mode,'+'))&&host_battery_mutation(AT_FDCWD,path))return NULL;
    char p[PATH_MAX];const char *q=mapped(path,p);if(!q)return NULL;
    FILE *(*f)(const char*,const char*)=dlsym(RTLD_NEXT,"fopen");return f?f(q,mode):NULL;
}
FILE *boot_fopen64(const char*,const char*) __asm__("fopen64");
FILE *boot_fopen64(const char *p,const char *m) { return fopen(p,m); }
int access(const char *path,int mode) {
    if((mode&W_OK)&&host_battery_mutation(AT_FDCWD,path))return -1;
    if(path&&!strcmp(path,"/dev/binder")&&boot_env("KEAL_VM_BINDER_SOCKET")) {
        if(mode&X_OK){errno=EACCES;return -1;}
        return private_binder_probe();
    }
    /* The HIDL domains are served by the in-process dead-object backend. Its
     * open() succeeds for O_RDWR, so access() must agree with open() instead of
     * falling through to mapped(), which answers ENODEV for these nodes.
     * This reports the transport that actually exists (a real fd with real
     * dead-object replies); it does not claim a live hwservicemanager. */
    if(path&&(!strcmp(path,"/dev/hwbinder")||!strcmp(path,"/dev/vndbinder"))&&
       guest_boot_environment("KEAL_VM_BINDER_SOCKET")) {
        if(mode&X_OK){errno=EACCES;return -1;}
        return 0;
    }
    char p[PATH_MAX];const char *q=mapped(path,p);if(!q)return -1;
    int (*f)(const char*,int)=dlsym(RTLD_NEXT,"access");return f?f(q,mode):-1;
}
int stat(const char *path,struct stat *st) {
    char p[PATH_MAX];const char *q=mapped(path,p);if(!q)return -1;
    int (*f)(const char*,struct stat*)=dlsym(RTLD_NEXT,"stat");return f?f(q,st):-1;
}
int lstat(const char *path,struct stat *st) {
    char p[PATH_MAX];const char *q=mapped(path,p);if(!q)return -1;
    int (*f)(const char*,struct stat*)=dlsym(RTLD_NEXT,"lstat");return f?f(q,st):-1;
}
int fstatat(int fd,const char *path,struct stat *st,int flags) {
    char p[PATH_MAX];const char *q=mapped(path,p);if(!q)return -1;
    int (*f)(int,const char*,struct stat*,int)=dlsym(RTLD_NEXT,"fstatat");return f?f(fd,q,st,flags):-1;
}
/* Mutation APIs use the same cooperative path mapping as reads. Real kernel
 * ownership is preserved; only installd-specific logical owner adaptation
 * below may accept an observed EPERM on a checked private inode. */
#include "guest_installd_owner.inc"
int mkdirat(int fd,const char *path,mode_t mode){
 if(host_battery_mutation(fd,path))return -1;
 char p[PATH_MAX];const char *q=mapped(path,p);if(!q)return -1;
 int (*f)(int,const char*,mode_t)=dlsym(RTLD_NEXT,"mkdirat");if(!f){errno=ENOSYS;return -1;}return f(fd,q,mode);
}
int mkdir(const char *path,mode_t mode){return mkdirat(AT_FDCWD,path,mode);}
int fchmodat(int fd,const char *path,mode_t mode,int flags){
 if(host_battery_mutation(fd,path))return -1;
 char p[PATH_MAX];const char *q=mapped(path,p);if(!q)return -1;
 int (*f)(int,const char*,mode_t,int)=dlsym(RTLD_NEXT,"fchmodat");if(!f){errno=ENOSYS;return -1;}return f(fd,q,mode,flags);
}
int chmod(const char *path,mode_t mode){return fchmodat(AT_FDCWD,path,mode,0);}
int fchownat(int fd,const char *path,uid_t uid,gid_t gid,int flags){
 if(host_battery_mutation(fd,path))return -1;
 char p[PATH_MAX];const char *q=mapped(path,p);if(!q)return -1;
 int (*f)(int,const char*,uid_t,gid_t,int)=dlsym(RTLD_NEXT,"fchownat");if(!f){errno=ENOSYS;return -1;}
 int result=f(fd,q,uid,gid,flags),saved=errno;
 if(result<0&&saved==EPERM&&installd_owner_role()&&q&&q[0]=='/'&&(flags==0||flags==AT_SYMLINK_NOFOLLOW)){
  int checked=installd_owner_fd(q);if(checked>=0){int adapted=installd_owner_adapt_fd(checked,uid,gid,saved);syscall(SYS_close,checked);if(adapted){errno=0;return 0;}}
 }
 errno=saved;return result;
}
int fchown(int fd,uid_t uid,gid_t gid){
 int (*f)(int,uid_t,gid_t)=dlsym(RTLD_NEXT,"fchown");if(!f){errno=ENOSYS;return -1;}
 int result=f(fd,uid,gid),saved=errno;
 if(result<0&&installd_owner_adapt_fd(fd,uid,gid,saved)){errno=0;return 0;}
 errno=saved;return result;
}
int chown(const char *path,uid_t uid,gid_t gid){return fchownat(AT_FDCWD,path,uid,gid,0);}
int lchown(const char *path,uid_t uid,gid_t gid){return fchownat(AT_FDCWD,path,uid,gid,AT_SYMLINK_NOFOLLOW);}
int unlinkat(int fd,const char *path,int flags){
 if(host_battery_mutation(fd,path))return -1;
 char p[PATH_MAX];const char *q=mapped(path,p);if(!q)return -1;
 int (*f)(int,const char*,int)=dlsym(RTLD_NEXT,"unlinkat");if(!f){errno=ENOSYS;return -1;}return f(fd,q,flags);
}
int unlink(const char *path){return unlinkat(AT_FDCWD,path,0);}
int rmdir(const char *path){return unlinkat(AT_FDCWD,path,AT_REMOVEDIR);}
int renameat(int oldfd,const char *oldpath,int newfd,const char *newpath){
 if(host_battery_mutation(oldfd,oldpath)||host_battery_mutation(newfd,newpath))return -1;
 char oldbuf[PATH_MAX],newbuf[PATH_MAX];const char *old=mapped(oldpath,oldbuf);if(!old)return -1;
 const char *new=mapped(newpath,newbuf);if(!new)return -1;
 int (*f)(int,const char*,int,const char*)=dlsym(RTLD_NEXT,"renameat");if(!f){errno=ENOSYS;return -1;}return f(oldfd,old,newfd,new);
}
int rename(const char *oldpath,const char *newpath){return renameat(AT_FDCWD,oldpath,AT_FDCWD,newpath);}
/* The original EventHub watches the literal guest paths /dev and /dev/input.
 * Without mapping, inotify_add_watch would target the host /dev, which is
 * denied for an app UID, and the original constructor asserts. Map the path
 * exactly like open()/opendir() do; never fall back to the host directory. */
int inotify_add_watch(int fd,const char *path,uint32_t mask) {
    char p[PATH_MAX];const char *q=mapped(path,p);if(!q)return -1;
    int (*f)(int,const char*,uint32_t)=dlsym(RTLD_NEXT,"inotify_add_watch");
    if(!f){errno=ENOSYS;return -1;}
    return f(fd,q,mask);
}
DIR *opendir(const char *path) {
    char p[PATH_MAX];const char *q=mapped(path,p);if(!q)return NULL;
    DIR *(*f)(const char*)=dlsym(RTLD_NEXT,"opendir");return f?f(q):NULL;
}
char *realpath(const char *path,char *resolved) {
    char p[PATH_MAX];const char *q=mapped(path,p);if(!q)return NULL;
    char *(*f)(const char*,char*)=dlsym(RTLD_NEXT,"realpath");return f?f(q,resolved):NULL;
}
ssize_t readlink(const char *path,char *buf,size_t len) {
    char p[PATH_MAX];const char *q=mapped(path,p);if(!q)return -1;
    ssize_t (*f)(const char*,char*,size_t)=dlsym(RTLD_NEXT,"readlink");return f?f(q,buf,len):-1;
}
int glob(const char *pattern,int flags,int (*error)(const char*,int),glob_t *result) {
    char p[PATH_MAX];const char *q=mapped(pattern,p);if(!q)return GLOB_ABORTED;
    int (*f)(const char*,int,int(*)(const char*,int),glob_t*)=dlsym(RTLD_NEXT,"glob");
    if(!f)return GLOB_ABORTED;int ret=f(q,flags,error,result);
    const char *root=boot_env("KEAL_VM_GUEST_ROOT");
    if(ret==0 && !prefix(pattern,root) && root) for(size_t i=0;i<result->gl_pathc;i++) {
        char *s=result->gl_pathv[i];if(prefix(s,root))memmove(s,s+strlen(root),strlen(s+strlen(root))+1);
    }
    return ret;
}
void *dlopen(const char *path,int flags) {
    char p[PATH_MAX];const char *q=mapped(path,p);if(path&&!q)return NULL;
    void *(*f)(const char*,int)=dlsym(RTLD_NEXT,"dlopen");return f?f(q,flags):NULL;
}
void *android_dlopen_ext(const char *path,int flags,const android_dlextinfo *info) {
    char p[PATH_MAX];const char *q=mapped(path,p);if(path&&!q)return NULL;
    void *(*f)(const char*,int,const android_dlextinfo*)=dlsym(RTLD_NEXT,"android_dlopen_ext");return f?f(q,flags,info):NULL;
}

/* The genuine SystemServer classloader must inherit already-loaded guest
 * runtime singletons. Otherwise a fresh classloader namespace can dlopen a
 * second libc after static TLS is fixed, which the original linker rejects.
 * Use the original namespace API's SHARED flag, scoped to the explicit guest
 * system-server role; retain its isolation/search/permitted-path flags. No
 * host namespace, ELF patch or TLS-error suppression is involved. */
struct android_namespace_t;
struct android_namespace_t *android_create_namespace(const char *name,const char *ld,const char *defaults,uint64_t type,const char *permitted,struct android_namespace_t *parent){
    struct android_namespace_t *(*create)(const char*,const char*,const char*,uint64_t,const char*,struct android_namespace_t*)=dlsym(RTLD_NEXT,"android_create_namespace");
    if(!create)return NULL;
    const char *role=boot_env("KEAL_VM_BOOT_ROLE");
    int system_role=role&&!strcmp(role,"system-server")&&name&&(strstr(name,"classloader")||!strncmp(name,"clns",4));
    if(system_role){
        struct android_namespace_t *(*get)(const char*)=dlsym(RTLD_NEXT,"android_get_exported_namespace");
        struct android_namespace_t *bootstrap=get?get("default"):NULL;
        if(!bootstrap)stop_message("GUEST_BOOT_ERROR exported private bootstrap namespace missing\n",121);
        parent=bootstrap;type|=2u; /* Original ANDROID_NAMESPACE_TYPE_SHARED. */
    }
    struct android_namespace_t *result=create(name,ld,defaults,type,permitted,parent);
    if(system_role){fprintf(stderr,"GUEST_SYSTEMSERVER_NAMESPACE name=%s inherited_guest_runtime=%s isolation_flags_preserved=yes host_namespace=no\n",name,result?"yes":"CREATE_FAILED");fflush(stderr);}
    return result;
}

static void load_properties(void) {
    loading_properties=1;char error[512];
    if(boot_env("KEAL_VM_PROPERTY_FILE")){
        if(gp_client_attach()){fprintf(stderr,"GUEST_BOOT_PROP_ERROR authenticated live property attachment failed errno=%d\n",errno);fflush(stderr);_exit(121);}
        if(guest_properties_load(&props,boot_env("KEAL_VM_GUEST_ROOT"),error,sizeof(error))){fprintf(stderr,"GUEST_BOOT_PROP_ERROR independent image metadata failed %s\n",error);fflush(stderr);_exit(121);}
        live_properties=1;property_ready=1;loading_properties=0;return;
    }
    if(guest_properties_load(&props,boot_env("KEAL_VM_GUEST_ROOT"),error,sizeof(error))) {
        fprintf(stderr,"GUEST_BOOT_PROP_ERROR %s\n",error);fflush(stderr);_exit(121);
    }
    // This is derived from the REAL authenticated private manager being live,
    // not a forged boot-completed value or a borrowed host service.
    if(boot_env("KEAL_VM_BINDER_SOCKET") && private_binder_probe()==0) {
        guest_property *items=realloc(props.items,(props.count+1)*sizeof(*items));
        if(!items)stop_message("GUEST_BOOT_PROP_ERROR readiness allocation failed\n",121);
        props.items=items;props.capacity=props.count+1;
        guest_property *ready=&props.items[props.count++];
        *ready=(guest_property){strdup("servicemanager.ready"),strdup("true"),strdup("runtime: authenticated private ServiceManager listener"),0};
        if(!ready->key||!ready->value||!ready->source)stop_message("GUEST_BOOT_PROP_ERROR readiness allocation failed\n",121);
        fprintf(stderr,"PRIVATE_SERVICE_MANAGER_READINESS source=authenticated-private-endpoint value=true no_boot_completed_claim=yes\n");fflush(stderr);
    }
    records=calloc(props.count,sizeof(*records));
    if(!records)stop_message("GUEST_BOOT_PROP_ERROR record allocation failed\n",121);
    for(size_t i=0;i<props.count;i++) {
        const guest_property *p=&props.items[i];size_t k=strlen(p->key),v=strlen(p->value);
        int is_long=v>=92;
        if(is_long&&strncmp(p->key,"ro.",3))stop_message("GUEST_BOOT_PROP_ERROR oversized mutable-property snapshot value\n",121);
        size_t bytes=96+k+1+(is_long?v+1:0);records[i]=calloc(1,bytes);
        if(!records[i])stop_message("GUEST_BOOT_PROP_ERROR record allocation failed\n",121);
        memcpy(records[i]->name,p->key,k+1);
        if(is_long) {
            const char notice[]="Use the property callback for a long value";
            memcpy(records[i]->payload,notice,sizeof(notice));
            uint32_t offset=(uint32_t)(96+k+1);memcpy(records[i]->payload+56,&offset,sizeof(offset));
            memcpy((char*)records[i]+offset,p->value,v+1);
            atomic_init(&records[i]->serial,((uint32_t)(sizeof(notice)-1)<<24)|(1u<<16)|2u);
        } else {memcpy(records[i]->payload,p->value,v+1);atomic_init(&records[i]->serial,((uint32_t)v<<24)|2u);}
    }
    property_ready=1;loading_properties=0;
    const guest_property *sdk=guest_property_find(&props,"ro.build.version.sdk");
    fprintf(stderr,"GUEST_BOOT_PROPERTIES_READY mode=immutable-native-snapshot files=%zu properties=%zu sdk=%s host_fallback=disabled_for_exported_property_hooks\n",props.files,props.count,sdk?sdk->value:"MISSING");
    fflush(stderr);
}
static void ensure_properties(void) { if(!loading_properties)pthread_once(&property_once,load_properties); }
static _Thread_local guest_property rebound_missing;
static _Thread_local char rebound_key[192];
static _Thread_local const guest_property *rebound;
/* Some bionic-internal lookups bind locally, bypassing interposed find(). Use
 * the real callback ONLY to identify that opaque handle's KEY; its host VALUE
 * is explicitly ignored. Select data solely from our guest snapshot. Unknown
 * keys are empty/missing, never a fallback to a host value. This remains an
 * incomplete property-area virtualization, not an isolation attestation. */
static void identify_foreign_key(void *cookie,const char *key,const char *ignored,uint32_t serial) {
    (void)cookie;(void)ignored;(void)serial;
    rebound=guest_property_find(&props,key);
    if(!rebound) {
        snprintf(rebound_key,sizeof(rebound_key),"%s",key);
        rebound_missing=(guest_property){rebound_key,"","guest snapshot: absent",0};rebound=&rebound_missing;
    }
}
static const guest_property *checked(const prop_info *pi) {
    ensure_properties();if(!property_ready||!pi)return NULL;
    for(size_t i=0;i<props.count;i++)if(pi==(const prop_info*)records[i])return &props.items[i];
    void (*read)(const prop_info*,void(*)(void*,const char*,const char*,uint32_t),void*)=dlsym(RTLD_NEXT,"__system_property_read_callback");
    if(!read)stop_message("GUEST_BOOT_PROP_ERROR cannot identify original opaque property handle\n",121);
    rebound=NULL;read(pi,identify_foreign_key,NULL);
    if(!rebound)stop_message("GUEST_BOOT_PROP_ERROR unidentified opaque property handle\n",121);
    fprintf(stderr,"GUEST_BOOT_PROP_REBOUND key=%s value_source=%s host_value_ignored=yes\n",rebound->key,rebound->source);fflush(stderr);
    return rebound;
}
const prop_info *__system_property_find(const char *key) {
    ensure_properties();if(!property_ready)return NULL;
    if(live_properties)return key?gp_native()->find(key):NULL;
    const guest_property *p=guest_property_find(&props,key);
    return p?(const prop_info*)records[p-props.items]:NULL;
}
static _Thread_local char live_foreign_key[256];
static void live_identify_key(void *cookie,const char *key,const char *ignored,uint32_t serial){(void)cookie;(void)ignored;(void)serial;snprintf(live_foreign_key,sizeof(live_foreign_key),"%s",key);}
static const prop_info *live_checked(const prop_info *pi){
    if(!pi)return NULL;if(gp_context_contains(pi))return pi;
    // Old opaque handles may predate private-context attachment. Keep their
    // original mappings, identify only the KEY, and NEVER use the host VALUE.
    live_foreign_key[0]=0;gp_native()->read_callback(pi,live_identify_key,NULL);
    return *live_foreign_key?gp_native()->find(live_foreign_key):NULL;
}
void __system_property_read_callback(const prop_info *pi,void (*callback)(void*,const char*,const char*,uint32_t),void *cookie) {
    ensure_properties();if(live_properties){const prop_info *q=live_checked(pi);if(q&&callback)gp_native()->read_callback(q,callback,cookie);else if(callback)callback(cookie,"","",0);return;}
    const guest_property *p=checked(pi);
    if(p&&callback) {
        uint32_t serial=2;
        for(size_t i=0;i<props.count;i++)if(p==&props.items[i]){serial=atomic_load(&records[i]->serial);break;}
        callback(cookie,p->key,p->value,serial);
    }
}
int __system_property_get(const char *key,char *value) {
    ensure_properties();if(live_properties)return key&&value?gp_native()->get(key,value):0;
    const guest_property *p=property_ready?guest_property_find(&props,key):NULL;
    size_t n=p?strlen(p->value):0;if(n>=PROP_VALUE_MAX)n=PROP_VALUE_MAX-1;
    if(value){if(n)memcpy(value,p->value,n);value[n]=0;}return (int)n;
}
int __system_property_read(const prop_info *pi,char *name,char *value) {
    ensure_properties();if(live_properties){const prop_info *q=live_checked(pi);if(q)return gp_native()->read(q,name,value);if(value)value[0]=0;return 0;}
    const guest_property *p=checked(pi);if(!p){if(value)value[0]=0;return 0;}
    if(name){strncpy(name,p->key,PROP_NAME_MAX-1);name[PROP_NAME_MAX-1]=0;}size_t n=strlen(p->value);if(n>=PROP_VALUE_MAX)n=PROP_VALUE_MAX-1;
    if(value){memcpy(value,p->value,n);value[n]=0;}return (int)n;
}
uint32_t __system_property_serial(const prop_info *pi) {
    ensure_properties();if(live_properties){const prop_info *q=live_checked(pi);return q?gp_native()->serial(q):0;}
    const guest_property *p=checked(pi);if(!p)return 0;
    for(size_t i=0;i<props.count;i++)if(p==&props.items[i])return atomic_load(&records[i]->serial);
    return 2;
}
uint32_t __system_property_area_serial(void) { ensure_properties();return live_properties?gp_native()->area_serial():2; }
const prop_info *__system_property_find_nth(unsigned n) { ensure_properties();if(live_properties)return gp_native()->find_nth(n);return property_ready&&n<props.count?(const prop_info*)records[n]:NULL; }
int __system_property_foreach(void (*callback)(const prop_info*,void*),void *cookie) {
    ensure_properties();if(!property_ready||!callback)return -1;
    if(live_properties)return gp_native()->foreach(callback,cookie);
    for(size_t i=0;i<props.count;i++)callback((const prop_info*)records[i],cookie);return 0;
}
int __system_property_set(const char *key,const char *value) {
    ensure_properties();if(live_properties){int result=gp_client_set(key,value);if(result){int saved=errno;fprintf(stderr,"GUEST_BOOT_PROP_WRITE_FAILED key=%s errno=%d\n",key?key:"NULL",saved);fflush(stderr);errno=saved;}return result;}
    (void)value;fprintf(stderr,"GUEST_BOOT_PROP_WRITE_BLOCKED key=%s readonly snapshot, no property service\n",key?key:"NULL");fflush(stderr);errno=EROFS;return -1;
}
bool __system_property_wait(const prop_info *pi,uint32_t old,uint32_t *serial,const struct timespec *timeout) {
    ensure_properties();
    if(live_properties){
        if(timeout&&(timeout->tv_sec<0||timeout->tv_nsec<0||timeout->tv_nsec>=1000000000L)){errno=EINVAL;return false;}
        const prop_info *q=pi?live_checked(pi):NULL;if(pi&&!q){errno=ENOENT;return false;}
        return gp_native()->wait(q,old,serial,timeout);
    }
    // This view is explicitly immutable. Wait for real timeout rather than
    // killing the whole VM when an ordinary background reader waits for change.
    ensure_properties();uint32_t current=pi?__system_property_serial(pi):2;
    if(current!=old){if(serial)*serial=current;return true;}
    if(timeout){
        if(timeout->tv_sec<0||timeout->tv_nsec<0||timeout->tv_nsec>=1000000000L){errno=EINVAL;return false;}
        struct timespec remaining=*timeout;while(nanosleep(&remaining,&remaining)&&errno==EINTR){}
        return false;
    }
    for(;;){struct timespec pause={1,0};nanosleep(&pause,NULL);}
}
uint32_t __system_property_wait_any(uint32_t serial) {
    uint32_t current=serial;(void)__system_property_wait(NULL,serial,&current,NULL);return current;
}
int android_get_device_api_level(void) {
    ensure_properties();if(live_properties){char value[PROP_VALUE_MAX];return gp_native()->get("ro.build.version.sdk",value)>0?atoi(value):0;}
    const guest_property *sdk=property_ready?guest_property_find(&props,"ro.build.version.sdk"):NULL;return guest_property_int(sdk,0);
}
/* Bootstrap's own JNI observer. Does not alter original Binder objects. */
JNIEXPORT jint JNICALL Java_keal_vm_guest_KealBootstrap_nativePrivateBinderStatus(JNIEnv *env,jclass type){
    (void)env;(void)type;return private_binder_transport_status();
}
static jint guest_bpf_fd_get(JNIEnv *env,jclass klass,jstring path,jint flags,jint key_size,jint value_size){
    (void)env;(void)klass;(void)path;(void)flags;(void)key_size;(void)value_size;
    int fd=open("/dev/null",O_RDWR|O_CLOEXEC);
    if(fd<0)return -1;
    return (jint)fd;
}
static jboolean guest_bpf_delete(JNIEnv *env,jclass klass,jint fd,jbyteArray key){(void)env;(void)klass;(void)fd;(void)key;return JNI_FALSE;}
static jboolean guest_bpf_find(JNIEnv *env,jclass klass,jint fd,jbyteArray key,jbyteArray value){(void)env;(void)klass;(void)fd;(void)key;(void)value;return JNI_FALSE;}
static jboolean guest_bpf_next(JNIEnv *env,jclass klass,jint fd,jbyteArray key,jbyteArray next){(void)env;(void)klass;(void)fd;(void)key;(void)next;return JNI_FALSE;}
static void guest_bpf_write(JNIEnv *env,jclass klass,jint fd,jbyteArray key,jbyteArray value,jint flags){(void)env;(void)klass;(void)fd;(void)key;(void)value;(void)flags;}
static void guest_bpf_sync(JNIEnv *env,jclass klass){(void)env;(void)klass;}
JNIEXPORT jint JNICALL Java_keal_vm_guest_KealBootstrap_nativeInstallBpfMapFallback(JNIEnv *env,jclass type,jclass bpf_class){
    (void)type;
    if(!env||!bpf_class)return EINVAL;
    JNINativeMethod methods[]={
        {"nativeBpfFdGet","(Ljava/lang/String;III)I",(void*)guest_bpf_fd_get},
        {"nativeDeleteMapEntry","(I[B)Z",(void*)guest_bpf_delete},
        {"nativeFindMapEntry","(I[B[B)Z",(void*)guest_bpf_find},
        {"nativeGetNextMapKey","(I[B[B)Z",(void*)guest_bpf_next},
        {"nativeSynchronizeKernelRCU","()V",(void*)guest_bpf_sync},
        {"nativeWriteToMapEntry","(I[B[BI)V",(void*)guest_bpf_write}
    };
    jint result=(*env)->RegisterNatives(env,bpf_class,methods,(jint)(sizeof(methods)/sizeof(methods[0])));
    fprintf(stderr,"GUEST_BPF_NATIVE_FALLBACK_REGISTER result=%d empty_fd_backend=/dev/null kernel_bpf_open=no map_entries_synthesized=no\n",result);fflush(stderr);
    return result;
}
JNIEXPORT jint JNICALL JNI_CreateJavaVM(JavaVM **vm,JNIEnv **env,void *args) {
    jint (*f)(JavaVM**,JNIEnv**,void*)=dlsym(RTLD_NEXT,"JNI_CreateJavaVM");
    if(!f)stop_message("GUEST_BOOT_ERROR invocation provider absent\n",121);
    fprintf(stderr,"BOOT_VM_CREATE_BEGIN\n");fflush(stderr);
    jint ret=f(vm,env,args);fprintf(stderr,"BOOT_VM_CREATE_RESULT=%d\n",ret);fflush(stderr);return ret;
}
/* Exact exported static function ABI inspected in the pinned guest ELF.
 * If the DSO binds an internal call locally this hook may not run; absence is
 * reported as unobserved, never invented as registration success. */
int boot_start_reg(JNIEnv*) __asm__("_ZN7android14AndroidRuntime8startRegEP7_JNIEnv");
int boot_start_reg(JNIEnv *env) {
    int (*f)(JNIEnv*)=dlsym(RTLD_NEXT,"_ZN7android14AndroidRuntime8startRegEP7_JNIEnv");
    if(!f)stop_message("GUEST_BOOT_ERROR AndroidRuntime registrar absent\n",121);
    fprintf(stderr,"BOOT_ANDROID_RUNTIME_REGISTRATION_BEGIN\n");fflush(stderr);
    int ret=f(env);fprintf(stderr,"BOOT_ANDROID_RUNTIME_REGISTRATION_RESULT=%d\n",ret);fflush(stderr);
    if(ret==0) {
        jclass klass=(*env)->FindClass(env,"android/os/SystemProperties");
        jmethodID get=klass?(*env)->GetStaticMethodID(env,klass,"getInt","(Ljava/lang/String;I)I"):NULL;
        jstring key=(*env)->NewStringUTF(env,"ro.build.version.sdk");
        jint sdk=get?(*env)->CallStaticIntMethod(env,klass,get,key,(jint)-1):-1;
        jclass version=(*env)->FindClass(env,"android/os/Build$VERSION");
        jfieldID field=version?(*env)->GetStaticFieldID(env,version,"SDK_INT","I"):NULL;
        jint build=field?(*env)->GetStaticIntField(env,version,field):-1;
        ensure_properties();int expected=guest_property_int(guest_property_find(&props,"ro.build.version.sdk"),0);
        if((*env)->ExceptionCheck(env)) {(*env)->ExceptionDescribe(env);stop_message("GUEST_BOOT_PROP_ERROR full-registry property verification threw\n",121);}
        fprintf(stderr,"BOOT_GUEST_PROPERTIES_AFTER_FULL_REGISTRATION sdk=%d build_sdk=%d expected_from_guest_file=%d\n",sdk,build,expected);fflush(stderr);
        if(sdk!=expected||build!=expected||expected<=0)stop_message("GUEST_BOOT_PROP_ERROR real framework JNI read wrong SDK\n",121);
    }
    return ret;
}
__attribute__((constructor)) static void boot_adapter_ready(void) {
    fprintf(stderr,"GUEST_BOOT_ADAPTER uid=%u euid=%u cooperative_paths_and_properties; no privilege emulation; host_binder_guard=enabled\n",(unsigned)getuid(),(unsigned)geteuid());
    fflush(stderr);ensure_properties();
}

/* Observe the real helper; never substitute native implementations or results. */
int jniRegisterNativeMethods(JNIEnv *env,const char *name,const JNINativeMethod *methods,int count) {
    int (*f)(JNIEnv*,const char*,const JNINativeMethod*,int)=dlsym(RTLD_NEXT,"jniRegisterNativeMethods");
    if(!f)stop_message("GUEST_BOOT_ERROR native registration helper absent\n",121);
    int ret=f(env,name,methods,count);
    fprintf(stderr,"BOOT_JNI_REGISTER class=%s methods=%d result=%d\n",name?name:"NULL",count,ret);
    fflush(stderr);return ret;
}
