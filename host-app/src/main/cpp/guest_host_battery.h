/* Explicit host-API -> original guest BatteryMonitor read-only filesystem view.
 * Cooperative libc routing, NOT a kernel sandbox. No host sysfs/Binder access.
 * A stale/missing snapshot is an error, never a fabricated battery reading. */
#ifndef KEAL_VM_HOST_BATTERY_H
#define KEAL_VM_HOST_BATTERY_H
#include <time.h>
static int host_battery_path(const char *path){return path&&(!strcmp(path,"/sys/class/power_supply")||!strncmp(path,"/sys/class/power_supply/",24));}
static int host_battery_map(const char *path,char out[PATH_MAX]){
 const char *base=boot_env("KEAL_VM_HOST_BATTERY_DIR");
 if(!host_battery_path(path))return 0;
 if(!base||!*base){errno=ENODEV;return -1;}
 char control[PATH_MAX],data[256];
 if(snprintf(control,sizeof(control),"%s/current",base)>=(int)sizeof(control)){errno=ENAMETOOLONG;return -1;}
 int fd=(int)syscall(SYS_openat,AT_FDCWD,control,O_RDONLY|O_NOFOLLOW|O_CLOEXEC,0);if(fd<0)return -1;
 ssize_t bytes=(ssize_t)syscall(SYS_read,fd,data,sizeof(data)-1);int saved=errno;syscall(SYS_close,fd);errno=saved;
 if(bytes<=0||bytes>=(ssize_t)sizeof(data)-1){errno=EPROTO;return -1;}data[bytes]=0;
 long long observed=0;char generation[96],extra;
 if(sscanf(data,"HOST_BATTERY_API_V1\n%lld\n%95[^\n]\n%c",&observed,generation,&extra)!=2||strncmp(generation,"sample-",7)){errno=EPROTO;return -1;}
 for(const char *p=generation+7;*p;p++)if((*p<'0'||*p>'9')&&*p!='-'){errno=EPROTO;return -1;}
 struct timespec now;if(clock_gettime(CLOCK_BOOTTIME,&now))return -1;
 long long age=(long long)now.tv_sec*1000+now.tv_nsec/1000000-observed;
 if(observed<=0||age<0||age>90000){errno=ESTALE;return -1;}
 if(snprintf(out,PATH_MAX,"%s/%s/power_supply%s",base,generation,path+23)>=PATH_MAX){errno=ENAMETOOLONG;return -1;}
 static _Atomic int logged;
 if(!atomic_exchange(&logged,1)){fprintf(stderr,"GUEST_HOST_BATTERY_API_VIEW source=host_Android_BatteryManager_ACTION_BATTERY_CHANGED readonly=yes freshness_max_ms=90000 no_host_power_control=yes original_HAL_consumption=not_inferred\n");fflush(stderr);}
 return 1;
}
/* Also reject ordinary openat mutation via an already opened view directory.
 * Raw syscalls remain outside this explicitly cooperative ABI adapter. */
static int host_battery_mutation(int dirfd,const char *path){
 if(!path)return 0;
 char clean[PATH_MAX];if(path[0]=='/'){if(normalize(path,clean,sizeof(clean)))return -1;path=clean;}
 if(host_battery_path(path)){errno=EROFS;return -1;}
 const char *base=boot_env("KEAL_VM_HOST_BATTERY_DIR");if(!base||!*base)return 0;
 if(path[0]=='/'){if(!strncmp(path,base,strlen(base))&&(path[strlen(base)]=='/'||!path[strlen(base)])){errno=EROFS;return -1;}return 0;}
 if(dirfd==AT_FDCWD)return 0;
 char proc[64],physical[PATH_MAX];snprintf(proc,sizeof(proc),"/proc/self/fd/%d",dirfd);
 ssize_t n=(ssize_t)syscall(SYS_readlinkat,AT_FDCWD,proc,physical,sizeof(physical)-1);
 if(n>0){physical[n]=0;if(!strncmp(physical,base,strlen(base))&&(physical[strlen(base)]=='/'||!physical[strlen(base)])){errno=EROFS;return -1;}}
 return 0;
}
#endif
