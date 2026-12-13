/* Exercises actual migrated decoder repeatedly in ONE process.
 * Termux development UID only; no Android guest boot claim. */
#define _GNU_SOURCE 1
#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>
_Atomic int keal_vm_boot_cancel;
extern int boot_unpack_archive(const char *,const char *);
static unsigned fds(void){DIR *d=opendir("/proc/self/fd");assert(d);unsigned n=0;struct dirent *e;while((e=readdir(d)))if(strcmp(e->d_name,".")&&strcmp(e->d_name,".."))n++;closedir(d);return n;}
static void remove_tree(const char *path){
 DIR *d=opendir(path);assert(d);struct dirent *e;
 while((e=readdir(d))){if(!strcmp(e->d_name,".")||!strcmp(e->d_name,".."))continue;char p[PATH_MAX];assert(snprintf(p,sizeof(p),"%s/%s",path,e->d_name)<(int)sizeof(p));struct stat s;assert(!lstat(p,&s));if(S_ISDIR(s.st_mode)){assert(!chmod(p,0700));remove_tree(p);}else assert(!unlink(p));}
 assert(!closedir(d));assert(!rmdir(path));
}
int main(int argc,char **argv){
 assert(argc==5); /* valid, truncated, traversal, work-dir */
 char root[PATH_MAX];assert(snprintf(root,sizeof(root),"%s/lifetime-XXXXXX",argv[4])<(int)sizeof(root));assert(mkdtemp(root));
 const unsigned baseline=fds();unsigned calls=0;
 for(unsigned round=0;round<100;round++)for(unsigned scenario=0;scenario<6;scenario++){
  char dest[PATH_MAX];assert(snprintf(dest,sizeof(dest),"%s/case-%u-%u",root,round,scenario)<(int)sizeof(dest));assert(!mkdir(dest,0700));
  atomic_store(&keal_vm_boot_cancel,scenario==3);
  struct rlimit old,limited;void (*handler)(int)=SIG_DFL;
  if(scenario==4){assert(!getrlimit(RLIMIT_FSIZE,&old));limited=old;limited.rlim_cur=1024;handler=signal(SIGXFSZ,SIG_IGN);assert(handler!=SIG_ERR);assert(!setrlimit(RLIMIT_FSIZE,&limited));}
  const char *source=scenario==1?argv[2]:scenario==2?argv[3]:scenario==5?"/definitely-missing-keal_vm-archive":argv[1];
  errno=0;int result=boot_unpack_archive(source,dest),error=errno;calls++;
  if(scenario==4){assert(!setrlimit(RLIMIT_FSIZE,&old));assert(signal(SIGXFSZ,handler)!=SIG_ERR);}
  if(scenario==0)assert(result==1);else assert(result==-1);
  if(scenario==3)assert(error==ECANCELED);
  if(scenario==4)assert(error==EFBIG);
  assert(fds()==baseline);remove_tree(dest);
 }
 atomic_store(&keal_vm_boot_cancel,0);assert(!rmdir(root));
 struct rusage usage;assert(!getrusage(RUSAGE_SELF,&usage));
 printf("RUST_UNPACK_LIFETIME_OK calls=%u success_truncated_traversal_cancel_write_failure_missing_source=yes FD_baseline=%u FD_baseline_restored_each_call=yes peak_rss_kib=%ld\n",calls,baseline,usage.ru_maxrss);
 return 0;
}
