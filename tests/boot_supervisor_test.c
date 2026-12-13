#define _GNU_SOURCE 1
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "../host-app/src/main/cpp/vm_boot.c"
extern char **environ;
static void *stop(void *unused){(void)unused;usleep(100000);Java_keal_vm_GuestRuntime_nativeStopBootAttempt(NULL,NULL);return NULL;}
int main(int argc,char **argv){
 assert(argc==2);char out[4096],err[4096];snprintf(out,sizeof(out),"%s/supervisor.stdout",argv[1]);snprintf(err,sizeof(err),"%s/supervisor.stderr",argv[1]);
 char *ok[]={"sh","-c","echo FULL_ANDROID_BOOT_OK; exit 0",NULL};
 keal_vm_boot_cancel=0;boot_child c=capture("/system/bin/sh",ok,environ,out,err,2000);assert(c.valid&&WIFEXITED(c.status)&&WEXITSTATUS(c.status)==0);assert(!strcmp(verdict(c,err),"EXITED_UNVERIFIED"));
 char *gate[]={"sh","-c","echo GUEST_BOOT_IPC_BLOCKED >&2; exit 122",NULL};c=capture("/system/bin/sh",gate,environ,out,err,2000);assert(!strcmp(verdict(c,err),"BLOCKED_PRIVATE_BINDER"));assert(!c.timed_out);
 char *hidl[]={"sh","-c","echo 'GUEST_BINDER_DOMAIN_UNAVAILABLE path=/dev/hwbinder errno=19' >&2; echo 'Fatal signal 11' >&2; exit 139",NULL};
 c=capture("/system/bin/sh",hidl,environ,out,err,2000);
 assert(!strcmp(verdict(c,err),"FAILED_FATAL"));
 char *apex[]={"sh","-c","echo 'Failed to getService in waitForService for apexservice:' >&2; "
     "echo 'ApexManager$ApexManagerImpl.getActiveApexInfos' >&2; "
     "echo 'GUEST_BINDER_DOMAIN_UNAVAILABLE path=/dev/hwbinder errno=19' >&2; echo 'Runtime aborting' >&2; exit 134",NULL};
 c=capture("/system/bin/sh",apex,environ,out,err,2000);
 assert(!strcmp(verdict(c,err),"BLOCKED_APEX_SERVICE"));assert(!c.timed_out);
 char *suspend_fatal[]={"sh","-c","echo 'Failed to get SystemSuspend service' >&2; "
     "echo 'Waited one second for android.system.suspend.ISystemSuspend/default' >&2; "
     "echo 'GUEST_BINDER_DOMAIN_UNAVAILABLE path=/dev/hwbinder errno=19' >&2; "
     "echo 'Runtime aborting...' >&2; exit 134",NULL};
 c=capture("/system/bin/sh",suspend_fatal,environ,out,err,2000);
 assert(!strcmp(verdict(c,err),"FAILED_FATAL"));assert(!c.timed_out);
 char *health[]={"sh","-c","echo 'GUEST_BOOT_PROP_WRITE_FAILED key=ctl.start errno=95' >&2; "
     "echo 'BatteryService: health: cannot register callback. (no supported health HAL service)' >&2; "
     "echo 'Failed to start service com.android.server.BatteryService: onStart threw an exception' >&2; "
     "echo 'FATAL EXCEPTION: main' >&2; exit 1",NULL};
 c=capture("/system/bin/sh",health,environ,out,err,2000);assert(!strcmp(verdict(c,err),"BLOCKED_HEALTH_SERVICE"));
 char *recovered_property_fatal[]={"sh","-c","echo 'GUEST_BOOT_PROP_WRITE_FAILED key=ctl.start errno=95' >&2; echo 'FATAL EXCEPTION: PackageManager' >&2; exit 1",NULL};
 c=capture("/system/bin/sh",recovered_property_fatal,environ,out,err,2000);assert(!strcmp(verdict(c,err),"FAILED_FATAL"));
 char *property_only[]={"sh","-c","echo 'GUEST_BOOT_PROP_WRITE_FAILED key=ctl.start errno=95' >&2; exit 1",NULL};
 c=capture("/system/bin/sh",property_only,environ,out,err,2000);assert(!strcmp(verdict(c,err),"BLOCKED_PROPERTY_POLICY"));
 char *health_warning[]={"sh","-c","echo 'no supported health HAL service' >&2; exit 0",NULL};
 c=capture("/system/bin/sh",health_warning,environ,out,err,2000);assert(!strcmp(verdict(c,err),"EXITED_UNVERIFIED"));
 char *suspend_wait[]={"sh","-c","echo 'Waited one second for android.system.suspend.ISystemSuspend/default' >&2; sleep 10",NULL};
 c=capture("/system/bin/sh",suspend_wait,environ,out,err,150);
 assert(c.valid&&c.timed_out);assert(!strcmp(verdict(c,err),"TIMEOUT_UNVERIFIED"));
 char *slow[]={"sh","-c","sleep 10",NULL};c=capture("/system/bin/sh",slow,environ,out,err,150);assert(c.valid&&WIFSIGNALED(c.status)&&c.timed_out&&c.kill_sent);assert(!strcmp(verdict(c,err),"TIMEOUT_UNVERIFIED"));
 keal_vm_boot_cancel=0;pthread_t thread;assert(!pthread_create(&thread,NULL,stop,NULL));c=capture("/system/bin/sh",slow,environ,out,err,3000);pthread_join(thread,NULL);assert(c.valid&&c.cancelled&&!c.timed_out);assert(!strcmp(verdict(c,err),"CANCELLED"));
 keal_vm_boot_cancel=0;char *fatal[]={"sh","-c","echo GUEST_DIAG_FATAL first_failure >&2; sleep 10",NULL};c=capture("/system/bin/sh",fatal,environ,out,err,150);assert(c.valid&&c.timed_out);assert(!strcmp(verdict(c,err),"FAILED_FATAL"));
 char *java_fatal[]={"sh","-c","echo 'E AndroidRuntime: FATAL EXCEPTION: main' >&2; echo 'java.lang.SecurityException: actual_guest_failure' >&2; kill -9 $$",NULL};
 c=capture("/system/bin/sh",java_fatal,environ,out,err,2000);assert(c.valid&&WIFSIGNALED(c.status)&&WTERMSIG(c.status)==SIGKILL);assert(!strcmp(verdict(c,err),"FAILED_FATAL"));
 char *watchdog[]={"sh","-c","echo '*** WATCHDOG KILLING SYSTEM PROCESS: blocked actual server' >&2; kill -9 $$",NULL};
 c=capture("/system/bin/sh",watchdog,environ,out,err,2000);assert(c.valid&&WIFSIGNALED(c.status)&&WTERMSIG(c.status)==SIGKILL);assert(!strcmp(verdict(c,err),"FAILED_FATAL"));
 char watchdog_excerpt[1024]={0};preview_fatal(watchdog_excerpt,sizeof(watchdog_excerpt),err,512);assert(strstr(watchdog_excerpt,"WATCHDOG KILLING SYSTEM PROCESS"));
 FILE *raw=fopen(err,"wb");assert(raw);for(int i=0;i<2000;i++)fputs("irrelevant startup output before actual fatal\n",raw);
 fputs("E AndroidRuntime: FATAL EXCEPTION: main\njava.lang.SecurityException: actual_guest_failure\n",raw);assert(!fclose(raw));
 struct stat before,after;assert(!stat(err,&before));char excerpt[2048]={0};preview_fatal(excerpt,sizeof(excerpt),err,1024);
 assert(strstr(excerpt,"FATAL EXCEPTION: main")&&strstr(excerpt,"java.lang.SecurityException: actual_guest_failure")&&!strstr(excerpt,"irrelevant startup"));assert(!stat(err,&after)&&before.st_size==after.st_size);
 memset(excerpt,0,sizeof(excerpt));preview_fatal(excerpt,sizeof(excerpt),err,32);assert(strstr(excerpt,"bounded"));
 raw=fopen(err,"wb");assert(raw);fputs("ordinary startup; no fatal marker\n",raw);assert(!fclose(raw));memset(excerpt,0,sizeof(excerpt));preview_fatal(excerpt,sizeof(excerpt),err,1024);assert(!*excerpt);
 puts("PASS: real Java self-SIGKILL classified fatal; bounded late-fatal UI excerpt preserves complete raw logs");
 int leak=open("/dev/null",O_RDONLY);assert(leak>=0);int inherited=fcntl(leak,F_DUPFD,512);assert(inherited>=512);close(leak);
 char command[256];snprintf(command,sizeof(command),"if test -e /proc/self/fd/%d; then exit 99; else exit 0; fi",inherited);
 char *fdcheck[]={"sh","-c",command,NULL};c=capture("/system/bin/sh",fdcheck,environ,out,err,2000);
 assert(c.valid&&WIFEXITED(c.status)&&WEXITSTATUS(c.status)==0);assert(fcntl(inherited,F_GETFD)>=0);close(inherited);
 assert(owned_boot_pid==0);
 puts("PASS: owned-group waitid supervision, timeout, cancellation, fatal-before-timeout, missing-Health vs recovered-property precedence; exit0 and arbitrary boot markers NEVER prove full Android boot");
 return 0;
}
