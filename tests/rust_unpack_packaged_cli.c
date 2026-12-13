/* Calls the exact library extracted from the signed APK, not a second build. */
#define _GNU_SOURCE 1
#include <assert.h>
#include <dlfcn.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>
int main(int argc,char **argv){
 if(argc!=5)return 2;
 void *library=dlopen(argv[1],RTLD_NOW|RTLD_LOCAL);if(!library){fprintf(stderr,"dlopen: %s\n",dlerror());return 4;}
 void *symbol=dlsym(library,"boot_unpack_archive");int(*unpack)(const char*,const char*)=NULL;_Static_assert(sizeof(symbol)==sizeof(unpack),"function pointer ABI");memcpy(&unpack,&symbol,sizeof(unpack));
 if(!unpack){fprintf(stderr,"dlsym: %s\n",dlerror());return 5;}
 /* Android libandroid and loader reserve address space at dlopen. Measure
  * AFTER loading dependencies; grant a bounded additional decoder budget.
  * The standalone decoder separately tests the absolute 96MiB AS cap. */
 FILE *maps=fopen("/proc/self/statm","r");unsigned long pages=0;
 if(!maps||fscanf(maps,"%lu",&pages)!=1)return 3;if(fclose(maps))return 3;
 rlim_t baseline=(rlim_t)pages*(rlim_t)sysconf(_SC_PAGESIZE);
 rlim_t headroom=(rlim_t)strtoull(argv[4],NULL,10)*1024*1024;
 struct rlimit limit={baseline+headroom,baseline+headroom};if(setrlimit(RLIMIT_AS,&limit))return 3;
 int files=unpack(argv[2],argv[3]),error=errno;struct rusage usage;getrusage(RUSAGE_SELF,&usage);
 printf("PACKAGED_RUST_UNPACK files=%d errno=%d peak_rss_kib=%ld additional_AS_budget_MiB=%s\n",files,error,usage.ru_maxrss,argv[4]);
 if(dlclose(library))return 6;return files>0?0:42;
}
