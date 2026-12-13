#define _GNU_SOURCE 1
#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
int main(int argc,char **argv){
 assert(argc==2);const char *path="/sys/class/power_supply/host_battery/capacity";
 if(strcmp(argv[1],"fresh")){errno=0;assert(open(path,O_RDONLY)==-1);int expected=!strcmp(argv[1],"stale")?ESTALE:!strcmp(argv[1],"invalid")?EPROTO:ENOENT;assert(errno==expected);puts("HOST_BATTERY_VIEW_UNAVAILABLE_OK no_host_sysfs_fallback=yes no_value_fabricated=yes test_fixture_only=yes");return 0;}
 int fd=open(path,O_RDONLY|O_CLOEXEC);assert(fd>=0);char data[16]={0};assert(read(fd,data,sizeof(data)-1)==3&&!strcmp(data,"41\n"));close(fd);
 DIR *d=opendir("/sys/class/power_supply");assert(d);int seen=0;struct dirent *e;while((e=readdir(d)))if(!strcmp(e->d_name,"host_battery"))seen++;closedir(d);assert(seen==1);
 errno=0;assert(open("/sys//class/./power_supply/host_battery/capacity",O_WRONLY)==-1&&errno==EROFS);
 errno=0;assert(open(path,O_WRONLY)==-1&&errno==EROFS);errno=0;assert(fopen(path,"w")==NULL&&errno==EROFS);errno=0;assert(unlink(path)==-1&&errno==EROFS);errno=0;assert(chmod(path,0600)==-1&&errno==EROFS);errno=0;assert(mkdir("/sys/class/power_supply/control",0700)==-1&&errno==EROFS);
 fd=open("/sys/class/power_supply/host_battery",O_RDONLY|O_DIRECTORY);assert(fd>=0);errno=0;assert(openat(fd,"capacity",O_WRONLY)==-1&&errno==EROFS);close(fd);
 puts("HOST_BATTERY_VIEW_FRESH_OK immutable_fixture_capacity=41 directory_visible=yes readonly_open_fopen_unlink_chmod_mkdir_openat=yes actual_shipped_adapter=yes test_fixture_only=yes host_API_measurement_verified=no");return 0;
}
