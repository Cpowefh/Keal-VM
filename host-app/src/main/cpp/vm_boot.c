/* Original Keal-VM genuine app_process/SystemServer startup experiment.
 * Separate supervisor from v8 regressions. Never reports full boot from an
 * exit code, an artificial marker, or the legacy prototype property store.
 */
#define _GNU_SOURCE 1
#include <jni.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <sys/types.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include "private_binder.h"
#include "vm_display.h"
extern int vm_display_start(const char*,const char*,const char*) __attribute__((weak));
extern void vm_display_stop(void) __attribute__((weak));
extern void vm_display_report(char*,size_t) __attribute__((weak));

static pthread_mutex_t boot_lock=PTHREAD_MUTEX_INITIALIZER;
static pid_t owned_boot_pid;
static pid_t owned_broker_pid;
static pid_t owned_composer_pid,owned_sf_pid,owned_bootanim_pid,owned_suspend_pid,owned_health_pid,owned_installd_pid,owned_power_pid;
static int boot_active;
_Atomic int keal_vm_boot_cancel;
typedef struct {pid_t pid;int valid,status,error,timed_out,kill_sent,cancelled,broker_failed,display_failed,health_failed;} boot_child;
static long long now_ms(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (long long)t.tv_sec*1000+t.tv_nsec/1000000;}
static void text(char *out,size_t cap,const char *format,...){size_t n=strlen(out);if(n>=cap-1)return;va_list a;va_start(a,format);vsnprintf(out+n,cap-n,format,a);va_end(a);}
static int boundary(const char *s){return s&&s[0]=='/'&&!strpbrk(s,"\r\n:#");}
static char *join(const char *a,const char *b){char *out=NULL;if(asprintf(&out,"%s%s",a,b)<0)return NULL;return out;}
/* Reads one `export KEY VALUE` entry from the guest init environment file.
 * This is the same source init uses to hand the classpath set to the child, so
 * the value is the guest's own declaration rather than a value we invent. */
static char *environ_export(const char *root,const char *relative,const char *key){
    char *file=join(root,relative);if(!file)return NULL;FILE *f=fopen(file,"r");free(file);if(!f)return NULL;
    size_t key_length=strlen(key);char *out=NULL,line[8192];
    while(fgets(line,sizeof(line),f)){
        if(strncmp(line,"export ",7))continue;
        if(strncmp(line+7,key,key_length)||line[7+key_length]!=' ')continue;
        line[strcspn(line,"\r\n")]=0;
        const char *value=line+8+key_length;
        if(!*value||strpbrk(value,"\r\n'\""))break;
        out=strdup(value);break;
    }
    fclose(f);return out;
}
static char *list_paths(const char *root,const char *relative,int physical,size_t *count){
    char *file=join(root,relative);if(!file)return NULL;FILE *f=fopen(file,"r");free(file);if(!f)return NULL;
    size_t used=0,cap=65536;char *out=calloc(1,cap);char line[PATH_MAX];*count=0;
    if(!out){fclose(f);return NULL;}
    while(fgets(line,sizeof(line),f)){
        if(!strchr(line,'\n')&&!feof(f)){errno=EOVERFLOW;goto fail;}
        line[strcspn(line,"\r\n")]=0;if(!*line||*line=='#')continue;
        if(!boundary(line)||strstr(line,"/../")||strstr(line,"/./")){errno=EINVAL;goto fail;}
        char *path=physical?join(root,line):strdup(line);if(!path)goto fail;
        if(used+strlen(path)+2>=cap){free(path);errno=EOVERFLOW;goto fail;}
        if(used)out[used++]=':';strcpy(out+used,path);used+=strlen(path);free(path);(*count)++;
    }
    if(ferror(f)||!*count)goto fail;fclose(f);return out;
fail: fclose(f);free(out);return NULL;
}
static int copy_file(const char *source,const char *target){
    FILE *a=fopen(source,"rb"),*b=NULL;if(!a)return -1;b=fopen(target,"wb");if(!b){fclose(a);return -1;}
    char buffer[16384];int ret=0;
    for(;;){
        size_t n=fread(buffer,1,sizeof(buffer),a);
        if(n&&fwrite(buffer,1,n,b)!=n){ret=-1;break;}
        if(n<sizeof(buffer)){if(ferror(a))ret=-1;break;}
    }
    if(fclose(a))ret=-1;if(fclose(b))ret=-1;return ret;
}
static int file_contains(const char *file,const char *needle){FILE *f=fopen(file,"r");if(!f)return 0;char b[8192];int found=0;while(fgets(b,sizeof(b),f))if(strstr(b,needle)){found=1;break;}fclose(f);return found;}
static void preview(char *out,size_t cap,const char *file,size_t limit){
    FILE *f=fopen(file,"rb");if(!f)return;char b[1025];size_t total=0;int truncated=0;
    while(total<limit){
        size_t request=limit-total>1024?1024:limit-total;
        size_t n=fread(b,1,request,f);
        if(n){b[n]=0;text(out,cap,"%s",b);total+=n;}
        if(n<request){if(ferror(f))text(out,cap,"\n[preview read error; raw file is preserved in full]\n");break;}
    }
    if(total==limit&&limit){
        if(ferror(f))text(out,cap,"\n[preview read error; raw file is preserved in full]\n");
        else if(!feof(f)){int extra=fgetc(f);if(extra!=EOF)truncated=1;else if(ferror(f))text(out,cap,"\n[preview read error; raw file is preserved in full]\n");}
    }
    if(truncated)text(out,cap,"\n[UI excerpt; raw file is preserved in full]\n");
    fclose(f);
}
/* Preserve the actual Java/native fatal in UI even after verbose startup.
 * Bounded scan and excerpt; the raw export is neither rewritten nor truncated.
 * Finding a diagnostic marker is NOT a service-ready/boot-completed proof. */
static void preview_fatal(char *out,size_t cap,const char *file,size_t limit){
    FILE *f=fopen(file,"rb");if(!f)return;char b[1025];size_t scanned=0,total=0;int found=0;
    while(scanned<16u*1024u*1024u&&fgets(b,sizeof(b),f)){
        size_t n=strlen(b);scanned+=n;
        if(!found&&(strstr(b,"Failure starting system services")||strstr(b,"FATAL EXCEPTION:")||strstr(b,"Runtime aborting")||strstr(b,"Fatal signal")||strstr(b,"GUEST_DIAG_FATAL")||strstr(b,"WATCHDOG KILLING SYSTEM PROCESS"))){
            found=1;text(out,cap,"--- observed fatal excerpt; complete raw file preserved ---\n");
        }
        if(found){size_t take=n>limit-total?limit-total:n;text(out,cap,"%.*s",(int)take,b);total+=take;if(total>=limit)break;}
    }
    if(found&&total>=limit)text(out,cap,"\n[fatal excerpt bounded; complete raw file preserved]\n");
    fclose(f);
}
static void show_child(char *out,size_t cap,const char *name,boot_child c){
    text(out,cap,"%s pid=%d ",name,c.pid);
    if(c.valid&&WIFEXITED(c.status))text(out,cap,"EXIT code=%d raw_wait_status=%d\n",WEXITSTATUS(c.status),c.status);
    else if(c.valid&&WIFSIGNALED(c.status))text(out,cap,"SIGNAL=%d raw_wait_status=%d\n",WTERMSIG(c.status),c.status);
    else text(out,cap,"WAIT_ERROR errno=%d\n",c.error);
    text(out,cap,"supervisor_timeout=%d supervisor_kill_sent=%d cancelled=%d broker_failed=%d display_failed=%d health_failed=%d\n",c.timed_out,c.kill_sent,c.cancelled,c.broker_failed,c.display_failed,c.health_failed);
}
/* Do not leak the Android parent application's unrelated descriptors across exec. */
static int descriptor_limit(void){struct rlimit limit;if(!getrlimit(RLIMIT_NOFILE,&limit)&&limit.rlim_max!=RLIM_INFINITY&&limit.rlim_max<=1048576)return (int)limit.rlim_max;return 1048576;}
static void close_child_descriptors(int limit){
    // Standard close() only: do not require an optional host-kernel syscall or
    // a broader seccomp allowlist than the installed Android app actually has.
    for(int fd=3;fd<limit;fd++)close(fd);
}
/* Only inspect owned, unreaped children. Native stop signals all their
 * groups under boot_lock, so observe cancellation and WNOHANG results in
 * the same critical section. Stop-induced exits are not service faults.
 * Do not clear failures that were already observed before a stop request. */
static int child_has_exited(pid_t child){
    if(child<=0)return 0;
    siginfo_t info={0};
    return waitid(P_PID,(id_t)child,&info,WEXITED|WNOHANG|WNOWAIT)==0&&info.si_pid==child;
}
static int observe_boot_children(boot_child *result,int check_services,int sent){
    pthread_mutex_lock(&boot_lock);
    int cancel=keal_vm_boot_cancel;
    if(!sent&&!cancel){
        if(child_has_exited(owned_broker_pid))result->broker_failed=1;
        if(check_services){
            if(child_has_exited(owned_composer_pid)||child_has_exited(owned_sf_pid)||child_has_exited(owned_suspend_pid))result->display_failed=1;
            if(child_has_exited(owned_health_pid))result->health_failed=1;
        }
    }
    pthread_mutex_unlock(&boot_lock);
    return cancel;
}
/* waitid(WNOWAIT) retains the child PID until group cleanup, preventing PID reuse
 * between inspecting an exit and signalling its owned process group. */
static boot_child capture(const char *program,char *const argv[],char *const env[],const char *output,const char *errors,int timeout){
    boot_child result={0};int a=open(output,O_CREAT|O_TRUNC|O_WRONLY|O_CLOEXEC,0600),b=open(errors,O_CREAT|O_TRUNC|O_WRONLY|O_CLOEXEC,0600);
    if(a<0||b<0){result.error=errno;if(a>=0)close(a);if(b>=0)close(b);return result;}
    int maxfd=descriptor_limit();pid_t parent=getpid();pid_t pid=fork();result.pid=pid;
    if(pid==0){
        if(prctl(PR_SET_PDEATHSIG,SIGKILL)||getppid()!=parent)_exit(126);
        if(setpgid(0,0)){static const char m[]="BOOT_CHILD_ERROR cannot establish owned process group\n";write(b,m,sizeof(m)-1);_exit(126);}
        dup2(a,STDOUT_FILENO);dup2(b,STDERR_FILENO);close(a);close(b);
        int input=open("/dev/null",O_RDONLY);if(input>=0){dup2(input,STDIN_FILENO);close(input);}
        close_child_descriptors(maxfd);
        execve(program,argv,env);static const char m[]="BOOT_CHILD_ERROR execve failed\n";write(STDERR_FILENO,m,sizeof(m)-1);_exit(127);
    }
    close(a);close(b);if(pid<0){result.error=errno;return result;}
    pthread_mutex_lock(&boot_lock);owned_boot_pid=pid;pthread_mutex_unlock(&boot_lock);
    long long end=now_ms()+timeout;int sent=0,snapshot=0;
    for(;;){
        siginfo_t info;memset(&info,0,sizeof(info));
        int check=waitid(P_PID,(id_t)pid,&info,WEXITED|WNOHANG|WNOWAIT);
        if(check<0&&errno!=EINTR){result.error=errno;break;}
        if(check==0&&info.si_pid==pid){
            pthread_mutex_lock(&boot_lock);
            if(keal_vm_boot_cancel)result.cancelled=1;
            if(getpgid(pid)==pid&&pid!=getpgrp())kill(-pid,SIGKILL);
            pid_t got;do{got=waitpid(pid,&result.status,0);}while(got<0&&errno==EINTR);
            result.valid=got==pid;if(got<0)result.error=errno;owned_boot_pid=0;
            pthread_mutex_unlock(&boot_lock);break;
        }
        if(!snapshot&&strstr(output,"/boot_stdout.log")&&file_contains(errors,"BOOT_ANDROID_RUNTIME_REGISTRATION_RESULT=0")){
            char source[128],target[PATH_MAX];const char *slash=strrchr(output,'/');
            snprintf(source,sizeof(source),"/proc/%d/status",pid);snprintf(target,sizeof(target),"%.*s/boot_guest_process.status",(int)(slash-output),output);
            snapshot=copy_file(source,target)==0;
        }
        int cancel=observe_boot_children(&result,strstr(output,"/boot_stdout.log")!=NULL,sent);
        if(!sent&&(cancel||result.broker_failed||result.display_failed||result.health_failed||now_ms()>=end)){
            result.cancelled=cancel;result.timed_out=!cancel&&!result.broker_failed&&!result.display_failed&&!result.health_failed;
            if(getpgid(pid)==pid&&pid!=getpgrp())result.kill_sent=kill(-pid,SIGKILL)==0;
            else result.kill_sent=kill(pid,SIGKILL)==0;
            sent=1;
        }
        struct timespec pause={0,20000000};nanosleep(&pause,NULL);
    }
    if(!result.valid){
        pthread_mutex_lock(&boot_lock);
        if(owned_boot_pid==pid){if(getpgid(pid)==pid&&pid!=getpgrp())kill(-pid,SIGKILL);else kill(pid,SIGKILL);while(waitpid(pid,&result.status,0)<0&&errno==EINTR){}owned_boot_pid=0;}
        pthread_mutex_unlock(&boot_lock);
    }
    return result;
}
static pid_t start_background_child(const char *program,char *const argv[],char *const env[],const char *out,const char *err){
    int a=open(out,O_WRONLY|O_TRUNC|O_CREAT|O_CLOEXEC,0600),b=open(err,O_WRONLY|O_TRUNC|O_CREAT|O_CLOEXEC,0600);
    if(a<0||b<0){if(a>=0)close(a);if(b>=0)close(b);return -1;}int maxfd=descriptor_limit();pid_t parent=getpid(),pid=fork();
    if(pid==0){if(prctl(PR_SET_PDEATHSIG,SIGKILL)||getppid()!=parent||setpgid(0,0))_exit(126);if(dup2(a,1)<0||dup2(b,2)<0)_exit(126);close(a);close(b);int input=open("/dev/null",O_RDONLY);if(input>=0){dup2(input,0);close(input);}close_child_descriptors(maxfd);execve(program,argv,env);_exit(127);}
    close(a);close(b);return pid;
}
static pid_t start_broker(const char *program,char *const argv[],char *const env[],const char *out,const char *err){
 pid_t pid=start_background_child(program,argv,env,out,err);if(pid>0){pthread_mutex_lock(&boot_lock);owned_broker_pid=pid;pthread_mutex_unlock(&boot_lock);}return pid;
}
static int wait_live_marker(pid_t pid,const char *file,const char *marker,int timeout){
 long long deadline=now_ms()+timeout;
 while(!keal_vm_boot_cancel&&now_ms()<deadline){
  siginfo_t info={0};if(waitid(P_PID,(id_t)pid,&info,WEXITED|WNOHANG|WNOWAIT)<0||info.si_pid==pid){errno=ECHILD;return -1;}
  if(file_contains(file,marker))return 0;
  struct timespec pause={0,20000000};nanosleep(&pause,NULL);
 }
 errno=keal_vm_boot_cancel?ECANCELED:ETIMEDOUT;return -1;
}
static void finish_display_children(char *report,size_t cap){
 pthread_mutex_lock(&boot_lock);pid_t *owned[]={&owned_bootanim_pid,&owned_sf_pid,&owned_composer_pid,&owned_health_pid,&owned_installd_pid,&owned_power_pid};
 for(unsigned i=0;i<6;i++){pid_t pid=*owned[i];if(pid<=0)continue;
  /* Owned, unreaped child pid/group, not a guessed process or host service. */
  if(getpgid(pid)==pid&&pid!=getpgrp())kill(-pid,SIGKILL);else kill(pid,SIGKILL);
  int status=0;pid_t got;do{got=waitpid(pid,&status,0);}while(got<0&&errno==EINTR);
  text(report,cap,"%s_CHILD_CLEANUP pid=%d raw_wait_status=%d reaped=%d\n",i==5?"POWER":i==4?"INSTALLD":i==3?"HEALTH":"DISPLAY",pid,status,got==pid);*owned[i]=0;
 }
 pid_t suspend_pid=owned_suspend_pid;owned_suspend_pid=0;
 pthread_mutex_unlock(&boot_lock);
 if(suspend_pid>0){
  if(getpgid(suspend_pid)==suspend_pid&&suspend_pid!=getpgrp())kill(-suspend_pid,SIGTERM);else kill(suspend_pid,SIGTERM);
  long long deadline=now_ms()+3000;siginfo_t info={0};
  do{memset(&info,0,sizeof(info));if(waitid(P_PID,(id_t)suspend_pid,&info,WEXITED|WNOHANG|WNOWAIT)<0&&errno!=EINTR)break;if(info.si_pid==suspend_pid)break;struct timespec p={0,10000000};nanosleep(&p,NULL);}while(now_ms()<deadline);
  int forced=info.si_pid!=suspend_pid;if(forced){if(getpgid(suspend_pid)==suspend_pid&&suspend_pid!=getpgrp())kill(-suspend_pid,SIGKILL);else kill(suspend_pid,SIGKILL);}
  int status=0;pid_t got;do{got=waitpid(suspend_pid,&status,0);}while(got<0&&errno==EINTR);
  text(report,cap,"SUSPEND_CHILD_CLEANUP pid=%d raw_wait_status=%d forced_kill=%d reaped=%d\n",suspend_pid,status,forced,got==suspend_pid);
 }
 if(vm_display_stop)vm_display_stop();
}
static int wait_broker(const char *name,const char *token){
    long long end=now_ms()+5000;
    do{
        if(keal_vm_boot_cancel){errno=ECANCELED;return -1;}
        int fd=socket(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0);struct sockaddr_un address;socklen_t length;
        if(fd>=0&&!pb_address(name,&address,&length)&&!connect(fd,(struct sockaddr*)&address,length)){
            struct timeval timeout={0,500000};setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout));setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof(timeout));
            struct pb_message *m=calloc(1,sizeof(*m));if(!m){close(fd);return -1;}
            pb_init(m,PB_HELLO);m->kind=PB_CONTROL;m->size=PB_TOKEN;memcpy(m->data,token,PB_TOKEN);
            int valid=!pb_send(fd,m)&&!pb_recv(fd,m,0)&&m->op==PB_ACK&&!m->status;
            pb_close_owned(m);free(m);close(fd);if(valid)return 0;
        }else if(fd>=0)close(fd);
        struct timespec pause={0,20000000};nanosleep(&pause,NULL);
    }while(now_ms()<end);errno=ETIMEDOUT;return -1;
}
static void finish_broker(char *report,size_t cap){
    pthread_mutex_lock(&boot_lock);pid_t pid=owned_broker_pid;
    if(pid>0){if(getpgid(pid)==pid&&pid!=getpgrp())kill(-pid,SIGTERM);else kill(pid,SIGTERM);
        int status=0;pid_t got;do{got=waitpid(pid,&status,0);}while(got<0&&errno==EINTR);
        if(got==pid)text(report,cap,"PRIVATE_BROKER_CLEANUP pid=%d raw_wait_status=%d\n",pid,status);owned_broker_pid=0;
    }pthread_mutex_unlock(&boot_lock);
}
static int session_secret(char token[PB_TOKEN+1]){
    unsigned char bytes[PB_TOKEN/2];int fd=open("/dev/urandom",O_RDONLY|O_CLOEXEC);if(fd<0)return -1;size_t at=0;
    while(at<sizeof(bytes)){ssize_t n=read(fd,bytes+at,sizeof(bytes)-at);if(n<0&&errno==EINTR)continue;if(n<=0){close(fd);return -1;}at+=(size_t)n;}
    close(fd);const char *hex="0123456789abcdef";for(size_t i=0;i<sizeof(bytes);i++){token[i*2]=hex[bytes[i]>>4];token[i*2+1]=hex[bytes[i]&15];}token[PB_TOKEN]=0;return 0;
}
static int configuration(const char *file,const char *root,const char *native,const char *logs,const char *libs){
    FILE *f=fopen(file,"w");if(!f)return -1;
    char names[8192]="keal_vm_guest,system,sphal,com_android_runtime,com_android_art,com_android_i18n,com_android_conscrypt";
    DIR *dir=NULL;char *apex=join(root,"/apex");if(apex)dir=opendir(apex);
    if(dir){struct dirent *e;while((e=readdir(dir))){if(strncmp(e->d_name,"com.",4))continue;char name[256];snprintf(name,sizeof(name),"%s",e->d_name);for(char *p=name;*p;p++){if(*p=='.')*p='_';else if(!isalnum((unsigned char)*p)&&*p!='_'){*p=0;break;}}
        char search[258];snprintf(search,sizeof(search),",%s",name);char surrounded[8194];snprintf(surrounded,sizeof(surrounded),",%s,",names);char exact[258];snprintf(exact,sizeof(exact),",%s,",name);
        if(*name&&!strstr(surrounded,exact)&&strlen(names)+strlen(search)+1<sizeof(names))strcat(names,search);
    }closedir(dir);}free(apex);
    fprintf(f,"# Private full-framework experiment, no host library fallback\ndir.keal_vm = %s\n[keal_vm]\nadditional.namespaces = %s\nnamespace.default.isolated = true\nnamespace.default.visible = true\nnamespace.default.search.paths = %s\nnamespace.default.permitted.paths = %s:%s:%s\n",native,names,libs,root,native,logs);
    char *save=NULL;for(char *n=strtok_r(names,",",&save);n;n=strtok_r(NULL,",",&save))fprintf(f,"namespace.%s.isolated = true\nnamespace.%s.visible = true\nnamespace.%s.permitted.paths = %s:%s:%s\nnamespace.%s.search.paths = %s\nnamespace.%s.links = default\nnamespace.%s.link.default.allow_all_shared_libs = true\n",n,n,n,root,native,logs,n,libs,n,n);
    int error=ferror(f);if(fclose(f))error=1;return error?-1:0;
}
static char *env_item(const char *key,const char *value){char *p=NULL;if(asprintf(&p,"%s=%s",key,value)<0)return NULL;return p;}
/* This is a narrower fatal verdict, not an authorization decision. Require
 * the failure-only Java observer and the actual uncaught exception from this
 * app_process. A timerfd error, installed package, stale marker or other
 * thread's crash is not sufficient. Old/incomplete logs keep FAILED_FATAL. */
static int alarm_uid_fatal(boot_child child,const char *errors){
    if(!child.valid||child.pid<=0)return 0;
    char marker[256],pid[64],cause[256],line[1024];
    snprintf(marker,sizeof(marker),"KEAL_ALARM_UID_CONFLICT pid=%d caller_uid=%u package=android installed=yes isSameApp=false original_exception_retained=yes desktop_verified=no\n",child.pid,getuid());
    snprintf(pid,sizeof(pid),"PID: %d\n",child.pid);
    snprintf(cause,sizeof(cause),"Caused by: java.lang.SecurityException: Permission Denial: getIntentSender() from pid=%d, uid=%u is not allowed to send as package android\n",child.pid,getuid());
    FILE *f=fopen(errors,"r");if(!f)return 0;
    enum { OBSERVER, FATAL, PID_LINE, SERVICE, CAUSE } phase=OBSERVER;
    size_t scanned=0;unsigned remaining=32;int found=0,continued=0;
    while(scanned<16u*1024u*1024u&&fgets(line,sizeof(line),f)){
        size_t n=strlen(line);scanned+=n;
        int fragment=continued;continued=!n||line[n-1]!='\n';
        if(phase!=OBSERVER&&(!remaining--||continued||fragment))break;
        if(continued||fragment)continue;
        if(strstr(line,"FATAL EXCEPTION:")){
            const char *fatal=strstr(line,"E AndroidRuntime: FATAL EXCEPTION:");
            if(phase!=FATAL||!fatal||strcmp(fatal,"E AndroidRuntime: FATAL EXCEPTION: main\n"))break;
            phase=PID_LINE;continue;
        }
        if(phase==OBSERVER){if(!strcmp(line,marker))phase=FATAL;continue;}
        if(phase==FATAL)continue;
        if(phase==PID_LINE){if(strcmp(line,pid))break;phase=SERVICE;continue;}
        if(phase==SERVICE){
            if(strcmp(line,"java.lang.RuntimeException: Failed to start service com.android.server.alarm.AlarmManagerService: onStart threw an exception\n"))break;
            phase=CAUSE;continue;
        }
        if(!strncmp(line,"\tat ",4))continue;
        found=!strcmp(line,cause);break;
    }
    fclose(f);return found;
}
static const char *verdict(boot_child c,const char *errors){
    if(c.cancelled)return "CANCELLED";
    if(c.broker_failed)return "FAILED_PRIVATE_BROKER";
    if(c.display_failed)return "FAILED_DISPLAY_SERVICE";
    if(c.health_failed)return "FAILED_HEALTH_PROCESS";
    // Preserve a failed APEX lookup when process cleanup subsequently aborts.
    if((file_contains(errors,"Waited one second for apexservice")&&file_contains(errors,"waitForApexService"))||
       (file_contains(errors,"Failed to getService in waitForService for apexservice:")&&
        file_contains(errors,"ApexManager$ApexManagerImpl.getActiveApexInfos")))return "BLOCKED_APEX_SERVICE";
    if(file_contains(errors,"Failed to create ashmem"))return "BLOCKED_SHARED_MEMORY";
    if(file_contains(errors,"TLS symbol")&&file_contains(errors,"using IE access model"))return "BLOCKED_NATIVE_NAMESPACE";
    if(file_contains(errors,"GUEST_BOOT_IPC_BLOCKED"))return "BLOCKED_PRIVATE_BINDER";
    /* A recovered optional ctl.start failure must not hide a subsequent real
     * framework fatal. Health is reported as the cause only when both the
     * terminal BatteryService error and missing real Health service occur. */
    if(file_contains(errors,"Failed to start service com.android.server.BatteryService: onStart threw an exception")&&
       file_contains(errors,"no supported health HAL service")&&file_contains(errors,"FATAL EXCEPTION:"))return "BLOCKED_HEALTH_SERVICE";
    if(alarm_uid_fatal(c,errors))return "BLOCKED_ALARM_PACKAGE_UID";
    if(file_contains(errors,"WATCHDOG KILLING SYSTEM PROCESS")||file_contains(errors,"FATAL EXCEPTION:")||file_contains(errors,"Runtime aborting")||file_contains(errors,"Fatal signal")||file_contains(errors,"GUEST_DIAG_FATAL")||
       (c.valid&&WIFSIGNALED(c.status)&&WTERMSIG(c.status)!=SIGKILL))return "FAILED_FATAL";
    if(file_contains(errors,"GUEST_BOOT_PROP_WRITE_FAILED"))return "BLOCKED_PROPERTY_POLICY";
    if(file_contains(errors,"GUEST_BOOT_PROPERTY_SERVICE_BLOCKED")||file_contains(errors,"GUEST_BOOT_PROP_WRITE_BLOCKED"))return "BLOCKED_PROPERTY_SERVICE";
    if(c.timed_out)return "TIMEOUT_UNVERIFIED";
    if(file_contains(errors,"GUEST_BOOT_PROP_ERROR")||file_contains(errors,"GUEST_BOOT_ERROR"))return "BLOCKED_BOOT_ADAPTER";
    if(c.valid&&WIFEXITED(c.status)&&WEXITSTATUS(c.status)==0)return "EXITED_UNVERIFIED";
    return "FAILED_PROCESS";
}
JNIEXPORT void JNICALL Java_keal_vm_GuestRuntime_nativeStopBootAttempt(JNIEnv *env,jobject self){
    (void)env;(void)self;pthread_mutex_lock(&boot_lock);keal_vm_boot_cancel=1;
    if(owned_boot_pid>0&&getpgid(owned_boot_pid)==owned_boot_pid&&owned_boot_pid!=getpgrp())kill(-owned_boot_pid,SIGKILL);
    pid_t display_pids[]={owned_composer_pid,owned_sf_pid,owned_bootanim_pid,owned_suspend_pid,owned_health_pid,owned_installd_pid,owned_power_pid};for(unsigned i=0;i<7;i++)if(display_pids[i]>0&&getpgid(display_pids[i])==display_pids[i]&&display_pids[i]!=getpgrp())kill(-display_pids[i],SIGKILL);
    if(owned_broker_pid>0&&getpgid(owned_broker_pid)==owned_broker_pid&&owned_broker_pid!=getpgrp())kill(-owned_broker_pid,SIGKILL);
    pthread_mutex_unlock(&boot_lock);
}
#include "guest_device_dirs.inc"
#include "vm_installd_dirs.inc"
JNIEXPORT jstring JNICALL Java_keal_vm_GuestRuntime_nativeBootAttempt(JNIEnv *env,jobject self,jstring root_arg,jstring logs_arg,jstring native_arg){
    (void)self;char report[32768]="FULL_BOOT_ATTEMPT build=20261214-keal-vm-0.0.2-Preview-surface2\nmode=native compatibility, no root/container/VM substitution\nrequested_entrypoint=com.android.server.SystemServer\n";
    pthread_mutex_lock(&boot_lock);if(boot_active){pthread_mutex_unlock(&boot_lock);return (*env)->NewStringUTF(env,"BOOT_ATTEMPT BUSY");}boot_active=1;pthread_mutex_unlock(&boot_lock);
    const char *ra=(*env)->GetStringUTFChars(env,root_arg,NULL),*la=NULL,*na=NULL;
    char root[PATH_MAX],logs[PATH_MAX],native[PATH_MAX];char *bcp=NULL,*logical=NULL,*system=NULL,*library=NULL,*libs=NULL,*preload=NULL,*image=NULL,*locations=NULL,*binary=NULL,*linker=NULL;
    char *items[64]={0};int nenv=0,root_lock=-1;size_t bc=0,sc=0,lc=0;
    if(!ra)goto done;la=(*env)->GetStringUTFChars(env,logs_arg,NULL);if(!la)goto done;na=(*env)->GetStringUTFChars(env,native_arg,NULL);if(!na)goto done;
    if(!realpath(ra,root)||!realpath(la,logs)||!realpath(na,native)||!boundary(root)||!boundary(logs)||!boundary(native)){text(report,sizeof(report),"PREFLIGHT_FAILED invalid private directories errno=%d\n",errno);goto done;}
    char lock_path[PATH_MAX];snprintf(lock_path,sizeof(lock_path),"%s/data/keal_vm-runtime.lock",root);
    root_lock=open(lock_path,O_RDWR|O_CREAT|O_NOFOLLOW|O_CLOEXEC,0600);struct stat root_lock_stat;
    if(root_lock<0||fstat(root_lock,&root_lock_stat)||!S_ISREG(root_lock_stat.st_mode)||root_lock_stat.st_uid!=getuid()||flock(root_lock,LOCK_EX|LOCK_NB)){text(report,sizeof(report),"PREFLIGHT_FAILED guest_root_busy_or_unsafe_lock errno=%d\n",errno);goto done;}
    bcp=list_paths(root,"/system/etc/keal_vm-bootclasspath.list",1,&bc);logical=list_paths(root,"/system/etc/keal_vm-bootclasspath.list",0,&lc);
    system=list_paths(root,"/system/etc/keal_vm-systemserverclasspath.list",1,&sc);library=list_paths(root,"/system/etc/keal_vm-boot-libraries.list",1,&lc);
    if(!bcp||!logical||!system||!library){text(report,sizeof(report),"PREFLIGHT_FAILED actual-image classpath lists unavailable errno=%d\n",errno);goto done;}
    text(report,sizeof(report),"bootclasspath_jars=%zu systemserver_classpath_jars=%zu\nidentity_scope=child inherits app UID, SELinux and kernel restrictions; local workspace identity is not device-app proof\n",bc,sc);
    char config[PATH_MAX],output[PATH_MAX],errors[PATH_MAX],list_out[PATH_MAX],list_err[PATH_MAX],dest[PATH_MAX];
    snprintf(config,sizeof(config),"%s/boot_ld.config.txt",logs);snprintf(output,sizeof(output),"%s/boot_stdout.log",logs);snprintf(errors,sizeof(errors),"%s/boot_stderr.log",logs);
    snprintf(list_out,sizeof(list_out),"%s/boot_linker_list.log",logs);snprintf(list_err,sizeof(list_err),"%s/boot_linker_list_error.log",logs);
    if(asprintf(&libs,"%s:%s:%s/vendor/lib64:%s/vendor/lib64/hw",native,library,root,root)<0)goto done;
    if(configuration(config,root,native,logs,libs)){text(report,sizeof(report),"PREFLIGHT_FAILED private linker config errno=%d\n",errno);goto done;}
    binary=join(native,"/libguestapp_process.so");linker=join(native,"/libguestlinker.so");
    if(asprintf(&preload,"%s/libguestdiag.so:%s/libguestboot.so",native,native)<0)goto done;
    image=join(root,"/data/keal_vm-no-image.art");if(asprintf(&locations,"-Xbootclasspath-locations:%s",logical)<0)goto done;
#define ENV(k,v) do{if(nenv>=63||!(items[nenv]=env_item(k,v)))goto done;nenv++;}while(0)
    ENV("PATH","/system/bin");ENV("TZ","UTC");ENV("LANG","en_US.UTF-8");ENV("LD_CONFIG_FILE",config);ENV("LD_LIBRARY_PATH",libs);ENV("LD_PRELOAD",preload);
    ENV("KEAL_VM_GUEST_ROOT",root);ENV("KEAL_VM_GUEST_ROOT_REAL",root);ENV("KEAL_VM_NATIVE_DIR",native);ENV("KEAL_VM_NATIVE_DIR_REAL",native);ENV("KEAL_VM_BOOT_LOG_DIR",logs);
    const char *keys[]={"ANDROID_ROOT","ANDROID_ART_ROOT","ANDROID_RUNTIME_ROOT","ANDROID_I18N_ROOT","ANDROID_TZDATA_ROOT","ANDROID_DATA","APEX_ROOT","ASEC_MOUNTPOINT","ANDROID_EXPAND","ANDROID_STORAGE"};
    const char *tails[]={"/system","/apex/com.android.art","/apex/com.android.runtime","/apex/com.android.i18n","/apex/com.android.tzdata","/data","/apex","/mnt/asec","/mnt/expand","/storage"};
    for(size_t i=0;i<sizeof(keys)/sizeof(keys[0]);i++){char *p=join(root,tails[i]);if(!p)goto done;char *value=env_item(keys[i],p);free(p);if(!value)goto done;items[nenv++]=value;}
    ENV("KEAL_VM_GRAPHICS_PASSTHROUGH","1");ENV("KEAL_VM_REDROID_STREAM_LIFETIME","1");ENV("KEAL_VM_COMPOSER_SERVICE_EXPERIMENT","1");ENV("KEAL_VM_DISPLAY_PROFILE","redroid-cpu-stream-rgba-v2");ENV("ANGLE_DEFAULT_PLATFORM","vulkan");ENV("KEAL_VM_SUSPEND_CONTROL_PROFILE","logical-no-kernel-v1");
    char host_battery_dir[PATH_MAX];snprintf(host_battery_dir,sizeof(host_battery_dir),"%s/host_battery",logs);ENV("KEAL_VM_HOST_BATTERY_DIR",host_battery_dir);ENV("KEAL_VM_ORIGINAL_HEALTH","1");
    ENV("BOOTCLASSPATH",bcp);ENV("SYSTEMSERVERCLASSPATH",system);
    /* The original init exports the standalone system server jar list next to
     * SYSTEMSERVERCLASSPATH. Zygote consumes it before forking system_server and
     * the resulting class loaders are what SystemServerClassLoaderFactory finds
     * already present. Without it the factory rejects every /apex standalone
     * jar. The value comes from the guest environment file, unmodified. */
    char *standalone=environ_export(root,"/data/system/environ/classpath","STANDALONE_SYSTEMSERVER_JARS");
    if(standalone){char *value=env_item("STANDALONE_SYSTEMSERVER_JARS",standalone);free(standalone);if(!value)goto done;if(nenv>=63){free(value);goto done;}items[nenv++]=value;}
    char bootstrap[PATH_MAX],apex_catalog[PATH_MAX],apex_receipt[PATH_MAX];
    snprintf(apex_receipt,sizeof(apex_receipt),"%s/.keal_vm-apex-ready",root);
    char catalog_id[65]={0},bootstrap_id[65]={0};FILE *receipt_file=fopen(apex_receipt,"r");
    int receipt_ok=0;
    if(receipt_file){char encoded[132]={0};size_t bytes=fread(encoded,1,sizeof(encoded)-1,receipt_file);int extra=fgetc(receipt_file);
        if(bytes==130&&extra==EOF&&encoded[64]=='\n'&&encoded[129]=='\n'){
            receipt_ok=1;for(int i=0;i<64;i++)if(!((encoded[i]>='0'&&encoded[i]<='9')||(encoded[i]>='a'&&encoded[i]<='f'))||!((encoded[65+i]>='0'&&encoded[65+i]<='9')||(encoded[65+i]>='a'&&encoded[65+i]<='f')))receipt_ok=0;
            if(receipt_ok){memcpy(catalog_id,encoded,64);memcpy(bootstrap_id,encoded+65,64);}
        }fclose(receipt_file);
    }
    if(!receipt_ok){text(report,sizeof(report),"PREFLIGHT_FAILED_APEX_RUNTIME invalid content-addressed receipt; old guest data preserved\n");goto done;}
    snprintf(bootstrap,sizeof(bootstrap),"%s/system/framework/keal_vm-bootstrap-%s.jar",root,bootstrap_id);
    snprintf(apex_catalog,sizeof(apex_catalog),"%s/system/etc/keal_vm-apex/catalog-%s.json",root,catalog_id);
    if(access(bootstrap,R_OK)||access(apex_catalog,R_OK)){text(report,sizeof(report),"PREFLIGHT_FAILED_APEX_RUNTIME real materialized APEX supplement unavailable errno=%d\n",errno);goto done;}
    char *launch_classpath=NULL;if(asprintf(&launch_classpath,"%s:%s",bootstrap,system)<0)goto done;
    char *launch_value=env_item("CLASSPATH",launch_classpath);free(launch_classpath);if(!launch_value)goto done;items[nenv++]=launch_value;
    text(report,sizeof(report),"bootstrap_entrypoint=keal.vm.guest.KealBootstrap\nreal_framework_entrypoint=com.android.server.SystemServer\nAPEX_provider=materialized_factory_catalog_readonly; no privileged mount/update claim\n");
    char *source=join(root,"/system/etc/keal_vm-bootclasspath.list");snprintf(dest,sizeof(dest),"%s/bootclasspath.list",logs);if(source){copy_file(source,dest);free(source);}
    source=join(root,"/system/etc/keal_vm-systemserverclasspath.list");snprintf(dest,sizeof(dest),"%s/systemserverclasspath.list",logs);if(source){copy_file(source,dest);free(source);}
    snprintf(dest,sizeof(dest),"%s/boot_host_process.status",logs);copy_file("/proc/self/status",dest);
    char *list_argv[]={linker,"--list",binary,NULL};boot_child resolved=capture(linker,list_argv,items,list_out,list_err,15000);show_child(report,sizeof(report),"LINKER_LIST",resolved);
    if(!resolved.valid||!WIFEXITED(resolved.status)||WEXITSTATUS(resolved.status)!=0){text(report,sizeof(report),"BOOT_ATTEMPT BLOCKED_LINKER\n");preview(report,sizeof(report),list_err,4000);goto done;}
    pthread_mutex_lock(&boot_lock);int cancelled=keal_vm_boot_cancel;pthread_mutex_unlock(&boot_lock);if(cancelled){text(report,sizeof(report),"BOOT_ATTEMPT CANCELLED\n");goto done;}
    char secret[PB_TOKEN+1],socket_name[96],broker_path[PATH_MAX],broker_out[PATH_MAX],broker_err[PATH_MAX];
    if(session_secret(secret)){text(report,sizeof(report),"BOOT_ATTEMPT FAILED_PRIVATE_BINDER_ENTROPY\n");goto done;}
    snprintf(socket_name,sizeof(socket_name),"keal_vm.%d.%.16s",getpid(),secret);
    ENV("KEAL_VM_BINDER_SOCKET",socket_name);ENV("KEAL_VM_BINDER_TOKEN",secret);ENV("KEAL_VM_BOOT_ROLE","system-server");
    char property_file[PATH_MAX];snprintf(property_file,sizeof(property_file),"%s/private_properties.area",logs);ENV("KEAL_VM_PROPERTY_FILE",property_file);
    char display_name[96];snprintf(display_name,sizeof(display_name),"keal_vm.frame.%d.%.16s",getpid(),secret);
    ENV("KEAL_VM_DISPLAY_SOCKET",display_name);ENV("KEAL_VM_DISPLAY_TOKEN",secret);
    if(!vm_display_start||vm_display_start(display_name,secret,logs)){text(report,sizeof(report),"BOOT_ATTEMPT FAILED_HOST_DISPLAY_LISTENER errno=%d\n",errno);goto done;}
    snprintf(broker_path,sizeof(broker_path),"%s/libguestbinderbroker.so",native);
    snprintf(broker_out,sizeof(broker_out),"%s/private_binder_stdout.log",logs);snprintf(broker_err,sizeof(broker_err),"%s/private_binder_stderr.log",logs);
    char *broker_env[64]={0};int bi=0;for(int i=0;i<nenv;i++)if(strncmp(items[i],"LD_PRELOAD=",11))broker_env[bi++]=items[i];
    char *broker_argv[]={linker,broker_path,NULL};pid_t broker=start_broker(linker,broker_argv,broker_env,broker_out,broker_err);
    if(broker<0||wait_broker(socket_name,secret)){text(report,sizeof(report),"BOOT_ATTEMPT FAILED_PRIVATE_BINDER_START errno=%d\n",errno);preview(report,sizeof(report),broker_err,4000);goto done;}
    text(report,sizeof(report),"PRIVATE_BROKER pid=%d authenticated_transport=READY host_binder=no real_app_uid_preserved=yes\n",broker);
    char health_path[PATH_MAX],health_out[PATH_MAX],health_err[PATH_MAX],health_marker[256];
    snprintf(health_path,sizeof(health_path),"%s/libguesthealthservice.so",native);
    snprintf(health_out,sizeof(health_out),"%s/health_stdout.log",logs);snprintf(health_err,sizeof(health_err),"%s/health_stderr.log",logs);
    char *health_argv[]={linker,health_path,NULL};
    pthread_mutex_lock(&boot_lock);owned_health_pid=start_background_child(linker,health_argv,items,health_out,health_err);pid_t health_pid=owned_health_pid;pthread_mutex_unlock(&boot_lock);
    snprintf(health_marker,sizeof(health_marker),"PRIVATE_SERVICE_REGISTER name=android.hardware.health.IHealth/default owner_pid=%d ",health_pid);
    if(health_pid<=0||wait_live_marker(health_pid,broker_err,health_marker,10000)){text(report,sizeof(report),"BOOT_ATTEMPT FAILED_ORIGINAL_HEALTH_SERVICE errno=%d\n",errno);preview(report,sizeof(report),health_err,3000);goto done;}
    text(report,sizeof(report),"ORIGINAL_HEALTH_PROCESS pid=%d actual_registration=observed data_source=host_Android_API_readonly_view host_snapshot_and_HAL_values=not_inferred no_host_power_control=yes\n",health_pid);
    /* Execute original daemon once with installd-only logged logical owner
     * profile. Physical kernel UID remains the host App UID; multi-UID
     * isolation is NOT available. Registration is not installation proof. */
    char installd_path[PATH_MAX],installd_out[PATH_MAX],installd_err[PATH_MAX],installd_marker[256];
    snprintf(installd_path,sizeof(installd_path),"%s/libguestinstalld.so",native);
    snprintf(installd_out,sizeof(installd_out),"%s/installd_stdout.log",logs);snprintf(installd_err,sizeof(installd_err),"%s/installd_stderr.log",logs);
    /* The original EventHub asserts if its /dev and /dev/input inotify watches
     * cannot be registered; both must be real directories in the guest tree. */
    if(prepare_guest_device_dirs(root)){text(report,sizeof(report),"BOOT_ATTEMPT FAILED_GUEST_DEVICE_DIRS errno=%d no_device_node_fabricated=yes\n",errno);goto done;}
    if(prepare_installd_parents(root)){text(report,sizeof(report),"BOOT_ATTEMPT FAILED_INSTALLD_PRIVATE_PARENTS errno=%d no_chown_or_layout_forgery=yes\n",errno);goto done;}
    if(!access(installd_path,R_OK)){
        char *installd_argv[]={linker,installd_path,NULL};
        char *installd_env[64]={0};int ie=0;
        for(int i=0;i<nenv;i++)if(strncmp(items[i],"KEAL_VM_BOOT_ROLE=",sizeof("KEAL_VM_BOOT_ROLE=")-1))installd_env[ie++]=items[i];
        installd_env[ie++]="KEAL_VM_BOOT_ROLE=installd";
        pthread_mutex_lock(&boot_lock);owned_installd_pid=start_background_child(linker,installd_argv,installd_env,installd_out,installd_err);pid_t installd_pid=owned_installd_pid;pthread_mutex_unlock(&boot_lock);
        snprintf(installd_marker,sizeof(installd_marker),"PRIVATE_SERVICE_REGISTER name=installd owner_pid=%d ",installd_pid);
        if(installd_pid>0&&!wait_live_marker(installd_pid,broker_err,installd_marker,5000))
            text(report,sizeof(report),"ORIGINAL_INSTALLD_PROCESS pid=%d actual_private_registration=observed app_data_operations=not_verified single_UID_logical_owner_profile=yes kernel_UID_unchanged=yes\n",installd_pid);
        else {
            int saved=errno;text(report,sizeof(report),"ORIGINAL_INSTALLD_UNAVAILABLE pid=%d errno=%d original_ELF=yes installer_ready=no APK_installation_unverified=yes failure_not_suppressed=yes automatic_retry=no\n",installd_pid,saved);
            preview(report,sizeof(report),installd_err,3000);
        }
    }else text(report,sizeof(report),"ORIGINAL_INSTALLD_UNAVAILABLE executable_missing=yes installer_ready=no APK_installation_unverified=yes\n");
    /* Original guest example Power HAL, not host hardware control. Its
     * real SupportInfo is consumed by original HintManagerService. No support
     * fields or successful hint results are synthesized by the shim. */
    char power_path[PATH_MAX],power_out[PATH_MAX],power_err[PATH_MAX],power_marker[256];
    snprintf(power_path,sizeof(power_path),"%s/libguestpowerservice.so",native);
    snprintf(power_out,sizeof(power_out),"%s/power_stdout.log",logs);snprintf(power_err,sizeof(power_err),"%s/power_stderr.log",logs);
    char *power_argv[]={linker,power_path,NULL};
    pthread_mutex_lock(&boot_lock);owned_power_pid=start_background_child(linker,power_argv,items,power_out,power_err);pid_t power_pid=owned_power_pid;pthread_mutex_unlock(&boot_lock);
    snprintf(power_marker,sizeof(power_marker),"PRIVATE_SERVICE_REGISTER name=android.hardware.power.IPower/default owner_pid=%d ",power_pid);
    if(power_pid<=0||wait_live_marker(power_pid,broker_err,power_marker,10000)){
        text(report,sizeof(report),"BOOT_ATTEMPT FAILED_ORIGINAL_POWER_SERVICE errno=%d ready_not_fabricated=yes\n",errno);preview(report,sizeof(report),power_err,3000);goto done;
    }
    text(report,sizeof(report),"ORIGINAL_POWER_PROCESS pid=%d actual_registration=observed original_example_HAL=yes hardware_power_capability=not_claimed host_power_control=no\n",power_pid);
    char suspend_path[PATH_MAX],suspend_out[PATH_MAX],suspend_err[PATH_MAX];
    snprintf(suspend_path,sizeof(suspend_path),"%s/libguestsuspendservice.so",native);
    snprintf(suspend_out,sizeof(suspend_out),"%s/suspend_control_stdout.log",logs);snprintf(suspend_err,sizeof(suspend_err),"%s/suspend_control_stderr.log",logs);
    char *suspend_argv[]={linker,suspend_path,NULL};
    pthread_mutex_lock(&boot_lock);owned_suspend_pid=start_background_child(linker,suspend_argv,items,suspend_out,suspend_err);pid_t suspend_pid=owned_suspend_pid;pthread_mutex_unlock(&boot_lock);
    if(suspend_pid<=0||wait_live_marker(suspend_pid,suspend_out,"LOGICAL_SUSPEND_SERVICES_REGISTERED",10000)){text(report,sizeof(report),"BOOT_ATTEMPT FAILED_LOGICAL_SUSPEND_SERVICE errno=%d\n",errno);preview(report,sizeof(report),suspend_err,3000);goto done;}
    text(report,sizeof(report),"LOGICAL_SUSPEND_PROCESS pid=%d actual_registration=observed kernel_suspend_capability=no\n",suspend_pid);
    char composer_path[PATH_MAX],composer_out[PATH_MAX],composer_err[PATH_MAX],sf_path[PATH_MAX],sf_out[PATH_MAX],sf_err[PATH_MAX];
    snprintf(composer_path,sizeof(composer_path),"%s/libguestcomposerservice.so",native);
    snprintf(composer_out,sizeof(composer_out),"%s/composer_stdout.log",logs);snprintf(composer_err,sizeof(composer_err),"%s/composer_stderr.log",logs);
    char *composer_argv[]={linker,composer_path,NULL};
    pthread_mutex_lock(&boot_lock);owned_composer_pid=start_background_child(linker,composer_argv,items,composer_out,composer_err);pid_t composer_pid=owned_composer_pid;pthread_mutex_unlock(&boot_lock);
    if(composer_pid<=0||wait_live_marker(composer_pid,composer_out,"COMPOSER_PRIVATE_SERVICE_REGISTERED",10000)){text(report,sizeof(report),"BOOT_ATTEMPT FAILED_COMPOSER_PROCESS errno=%d\n",errno);preview(report,sizeof(report),composer_err,3000);goto done;}
    /* Original executables are loaded by original linker; app-private image
     * mappings use the existing cooperative EXEC handling, not ELF patches. */
    snprintf(sf_path,sizeof(sf_path),"%s/libguestsurfaceflinger.so",native);
    snprintf(sf_out,sizeof(sf_out),"%s/surfaceflinger_stdout.log",logs);snprintf(sf_err,sizeof(sf_err),"%s/surfaceflinger_stderr.log",logs);
    char *sf_argv[]={linker,sf_path,NULL};
    pthread_mutex_lock(&boot_lock);owned_sf_pid=start_background_child(linker,sf_argv,items,sf_out,sf_err);pid_t sf_pid=owned_sf_pid;pthread_mutex_unlock(&boot_lock);
    if(sf_pid<=0){text(report,sizeof(report),"BOOT_ATTEMPT FAILED_SURFACEFLINGER_SPAWN errno=%d\n",errno);goto done;}
    text(report,sizeof(report),"COMPOSER_PROCESS pid=%d registered=observed stable_conformance=unclaimed\nSURFACEFLINGER_PROCESS pid=%d original_ELF=yes lookup_and_frames=not_inferred\n",composer_pid,sf_pid);
    char anim_path[PATH_MAX],anim_out[PATH_MAX],anim_err[PATH_MAX];
    snprintf(anim_path,sizeof(anim_path),"%s/libguestbootanimation.so",native);snprintf(anim_out,sizeof(anim_out),"%s/bootanimation_stdout.log",logs);snprintf(anim_err,sizeof(anim_err),"%s/bootanimation_stderr.log",logs);
    char *anim_argv[]={linker,anim_path,NULL};
    pthread_mutex_lock(&boot_lock);owned_bootanim_pid=start_background_child(linker,anim_argv,items,anim_out,anim_err);pthread_mutex_unlock(&boot_lock);
    text(report,sizeof(report),"BOOTANIMATION_PROCESS requested_once=yes real_original_executable=yes desktop_claim=no\n");
    char *image_option=NULL,*cmd_dir=join(root,"/system/bin");if(asprintf(&image_option,"-Ximage:%s",image)<0){free(cmd_dir);goto done;}
    char *argv[]={linker,binary,"-Xint","-Xusejit:false","-Xnoimage-dex2oat",image_option,locations,cmd_dir,"--nice-name=keal_vm-system-server","keal.vm.guest.KealBootstrap",NULL};
    boot_child child=capture(linker,argv,items,output,errors,180000);free(image_option);free(cmd_dir);show_child(report,sizeof(report),"APP_PROCESS",child);
    text(report,sizeof(report),"VM_CREATED=%s\nANDROID_RUNTIME_NATIVE_REGISTRATION_COMPLETED=%s\n",file_contains(errors,"BOOT_VM_CREATE_RESULT=0")?"OBSERVED_DIRECTLY":file_contains(errors,"BOOT_ANDROID_RUNTIME_REGISTRATION_BEGIN")?"OBSERVED_VIA_REAL_FRAMEWORK_REGISTRATION":"NOT_OBSERVED",file_contains(errors,"BOOT_ANDROID_RUNTIME_REGISTRATION_RESULT=0")?"OBSERVED":"NOT_OBSERVED");
    if(file_contains(errors,"GUEST_BINDER_DOMAIN_UNAVAILABLE path=/dev/hwbinder\n")||
       file_contains(errors,"GUEST_BINDER_DOMAIN_UNAVAILABLE path=/dev/hwbinder "))
        text(report,sizeof(report),"HIDL_DOMAIN_REQUEST=UNAVAILABLE\n");
    if(file_contains(errors,"Failed to get SystemSuspend service")||
       file_contains(errors,"Waited one second for android.system.suspend.ISystemSuspend/default"))
        text(report,sizeof(report),"SYSTEM_SUSPEND_REQUEST=UNAVAILABLE\n");
    preview_fatal(report,sizeof(report),errors,6000);
    text(report,sizeof(report),"--- stdout excerpt; full file preserved ---\n");preview(report,sizeof(report),output,3000);
    text(report,sizeof(report),"--- stderr from beginning; first failure retained ---\n");preview(report,sizeof(report),errors,11000);
    const char *outcome=verdict(child,errors);
    if(!strcmp(outcome,"BLOCKED_ALARM_PACKAGE_UID"))
        text(report,sizeof(report),"\nBOOT_FATAL service=AlarmManagerService cause=getIntentSender_package_UID_mismatch caller_uid=%u package=android original_denial=yes desktop_verified=no\n",getuid());
    text(report,sizeof(report),"\n==> BOOT_ATTEMPT %s\n",outcome);
#undef ENV
done:
    finish_display_children(report,sizeof(report));
    if(vm_display_report){char display_status[512];vm_display_report(display_status,sizeof(display_status));text(report,sizeof(report),"HOST_DISPLAY_STATS %s\n",display_status);}
    finish_broker(report,sizeof(report));
    if(!strstr(report,"==> BOOT_ATTEMPT ")){
        const char *status=keal_vm_boot_cancel?"CANCELLED":strstr(report,"BLOCKED_LINKER")?"BLOCKED_LINKER":strstr(report,"FAILED_PRIVATE_BINDER")?"FAILED_PRIVATE_BROKER":"FAILED_PREFLIGHT";
        text(report,sizeof(report),"\n==> BOOT_ATTEMPT %s\n",status);
    }
    text(report,sizeof(report),"desktop_verified=no\nfull_Android_boot_verified=false\nSystemServer/Launcher readiness is not inferred from VM creation, JNI registration or exit0.\nNo sys.boot_completed property is forged. Raw startup files are exported independently.\n");
    if(root_lock>=0)close(root_lock);
    for(int i=0;i<nenv;i++)free(items[i]);free(bcp);free(logical);free(system);free(library);free(libs);free(preload);free(image);free(locations);free(binary);free(linker);
    if(na)(*env)->ReleaseStringUTFChars(env,native_arg,na);if(la)(*env)->ReleaseStringUTFChars(env,logs_arg,la);if(ra)(*env)->ReleaseStringUTFChars(env,root_arg,ra);
    pthread_mutex_lock(&boot_lock);boot_active=0;owned_boot_pid=0;pthread_mutex_unlock(&boot_lock);
    return (*env)->NewStringUTF(env,report);
}

JNIEXPORT void JNICALL Java_keal_vm_GuestRuntime_nativeResetBootCancellation(JNIEnv *env,jobject self){
    (void)env;(void)self;pthread_mutex_lock(&boot_lock);if(!boot_active)keal_vm_boot_cancel=0;pthread_mutex_unlock(&boot_lock);
}
