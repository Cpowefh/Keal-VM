#define _GNU_SOURCE 1
#include <signal.h>
#include <ucontext.h>
#include <unistd.h>
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
static struct sigaction prior[NSIG];
static void observe(int sig,siginfo_t *info,void *opaque){
 ucontext_t *ctx=opaque;char out[1024];Dl_info pc={0},lr={0};dladdr((void*)ctx->uc_mcontext.pc,&pc);dladdr((void*)ctx->uc_mcontext.regs[30],&lr);
 int n=snprintf(out,sizeof(out),"DEVELOPMENT_ORIGINAL_INSTALLD_CRASH signal=%d code=%d addr=%p pc=%llx image=%s offset=%llx lr_image=%s lr_offset=%llx x0=%llx x1=%llx x2=%llx original_handler_chained=yes\n",sig,info->si_code,info->si_addr,(unsigned long long)ctx->uc_mcontext.pc,pc.dli_fname?pc.dli_fname:"?",(unsigned long long)(ctx->uc_mcontext.pc-(uintptr_t)pc.dli_fbase),lr.dli_fname?lr.dli_fname:"?",(unsigned long long)(ctx->uc_mcontext.regs[30]-(uintptr_t)lr.dli_fbase),(unsigned long long)ctx->uc_mcontext.regs[0],(unsigned long long)ctx->uc_mcontext.regs[1],(unsigned long long)ctx->uc_mcontext.regs[2]);if(n>0)write(2,out,n<sizeof(out)?n:sizeof(out)-1);
 if(prior[sig].sa_flags&SA_SIGINFO){prior[sig].sa_sigaction(sig,info,opaque);return;}
 if(prior[sig].sa_handler&&prior[sig].sa_handler!=SIG_IGN){prior[sig].sa_handler(sig);return;}
 sigaction(sig,&prior[sig],0);raise(sig);
}
__attribute__((constructor))static void init(void){for(unsigned i=0;i<3;i++){int sig=(int[]){SIGSEGV,SIGBUS,SIGABRT}[i];struct sigaction action={0};action.sa_sigaction=observe;action.sa_flags=SA_SIGINFO|SA_ONSTACK;sigemptyset(&action.sa_mask);sigaction(sig,&action,&prior[sig]);}write(2,"DEVELOPMENT_INSTALLD_CRASH_OBSERVER_READY\n",sizeof("DEVELOPMENT_INSTALLD_CRASH_OBSERVER_READY\n")-1);}
