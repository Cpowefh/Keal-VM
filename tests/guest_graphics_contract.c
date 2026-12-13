/* Pin-specific ABI/delegation/lifetime tests, never a fabricated C++ object.
 * The original libc++ initializes/destroys its 24-byte arm64 string storage;
 * factory objects and all RefBase operations come from original guest DSOs. */
#define _GNU_SOURCE 1
#include <assert.h>
#include <dirent.h>
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
void call_original_sp_abi(void *,const void *,void **);
__asm__(".text\n.p2align 2\n.global call_original_sp_abi\n.type call_original_sp_abi,%function\ncall_original_sp_abi:\nbti c\nmov x16,x0\nmov x0,x1\nmov w1,wzr\nmov x8,x2\nbr x16\n");
static unsigned fd_count(void){DIR *d=opendir("/proc/self/fd");assert(d);unsigned count=0;while(readdir(d))count++;closedir(d);return count;}
int main(int argc,char **argv){
 int disabled=argc>1&&!strcmp(argv[1],"disabled");
 int rejected=argc>1&&!strcmp(argv[1],"rejected"),expect_null=disabled||rejected;
 void *cpp=dlopen("libc++.so",RTLD_NOW|RTLD_LOCAL),*utils=dlopen("libutils.so",RTLD_NOW|RTLD_LOCAL);assert(cpp&&utils);
 void *(*assign)(void*,const char*)=(void *(*)(void*,const char*))dlsym(cpp,"_ZNSt3__112basic_stringIcNS_11char_traitsIcEENS_9allocatorIcEEE6assignEPKc");
 void (*destroy)(void*)=(void (*)(void*))dlsym(cpp,"_ZNSt3__112basic_stringIcNS_11char_traitsIcEENS_9allocatorIcEEED1Ev");
 void (*dec)(const void*,const void*)=(void (*)(const void*,const void*))dlsym(utils,"_ZNK7android7RefBase9decStrongEPKv");
 int (*strong)(const void*)=(int (*)(const void*))dlsym(utils,"_ZNK7android7RefBase14getStrongCountEv");assert(assign&&destroy&&dec&&strong);
 const char *symbols[]={"_ZN7android8hardware8graphics6mapper4V2_07IMapper10getServiceERKNSt3__112basic_stringIcNS5_11char_traitsIcEENS5_9allocatorIcEEEEb","_ZN7android8hardware8graphics9allocator4V2_010IAllocator10getServiceERKNSt3__112basic_stringIcNS5_11char_traitsIcEENS5_9allocatorIcEEEEb"};
 _Alignas(8) unsigned char name[24]={0};assign(name,"default");
 for(unsigned service=0;service<2;service++){
  void *get=dlsym(RTLD_DEFAULT,symbols[service]);assert(get);unsigned baseline=0;
  for(unsigned i=0;i<(expect_null?1u:256u);i++){
   void *object=(void*)(uintptr_t)0x1234;call_original_sp_abi(get,name,&object);
   if(expect_null){assert(!object);break;}
   assert(object);const intptr_t *vtable=*(const intptr_t *const*)object;intptr_t offset=vtable[-3];assert(offset>=0&&offset<=4096);
   const void *refbase=(const unsigned char*)object+offset;assert(strong(refbase)==1);dec(refbase,&object);
   unsigned current=fd_count();if(!i)baseline=current;else assert(current==baseline);
  }
 }
 destroy(name);memset(name,0,sizeof(name));assign(name,"keal_vm.missing.instance");
 for(unsigned service=0;service<2;service++){void *object=(void*)(uintptr_t)0x1234;call_original_sp_abi(dlsym(RTLD_DEFAULT,symbols[service]),name,&object);assert(!object);}
 destroy(name);
 printf("GUEST_GRAPHICS_ABI_CONTRACT_OK enabled=%s real_refbase_lifetimes=%u missing-instance=original-null disabled=original-delegation fd-count=stable\n",disabled?"no":"yes",expect_null?0:512);return 0;
}
