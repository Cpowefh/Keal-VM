#define _GNU_SOURCE 1
#include <errno.h>
#include <stdio.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <sys/resource.h>
_Atomic int keal_vm_boot_cancel;
extern int boot_unpack_archive(const char*,const char*);
int main(int argc,char **argv){
 if(argc<3)return 2;
 if(argc>3){struct rlimit limit={(rlim_t)strtoull(argv[3],NULL,10)*1024*1024,(rlim_t)strtoull(argv[3],NULL,10)*1024*1024};if(setrlimit(RLIMIT_AS,&limit))return 3;}
 int count=boot_unpack_archive(argv[1],argv[2]);struct rusage usage;getrusage(RUSAGE_SELF,&usage);
 printf("files=%d errno=%d peak_rss_kib=%ld\n",count,errno,usage.ru_maxrss);
 return count>0?0:42;
}
