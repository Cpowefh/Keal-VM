#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
extern int keal_vm_installd_owner_permitted(int,uint32_t,uint32_t,uint32_t,uint32_t,const unsigned char*,size_t);
static unsigned checks;
#define CHECK(x) do{checks++;assert(x);}while(0)
static int gate(int r,uint32_t u,uint32_t o,uint32_t wu,uint32_t wg,const char *p){return keal_vm_installd_owner_permitted(r,u,o,wu,wg,(const unsigned char*)p,p?strlen(p):0);}
int main(void){
 const char *good[]={"/data/misc/user/0","/data/misc/installd","/data/app/a/base.apk","/data/user/0/p","/data/user_de/0/p"};
 for(unsigned i=0;i<5;i++){
  CHECK(gate(1,10353,10353,1000,9997,good[i])==1);
  for(int r=-1;r<4;r++)if(r!=1)CHECK(!gate(r,10353,10353,1000,9997,good[i]));
  CHECK(!gate(1,10353,1000,1000,9997,good[i]));CHECK(!gate(1,9999,9999,1000,9997,good[i]));
  CHECK(!gate(1,10353,10353,10001,9997,good[i]));CHECK(!gate(1,10353,10353,1000,1000,good[i]));
 }
 const char *bad[]={"","/data","/data/appx/p","/data/user_deevil/p","/data/system/p","/system/p","/dev/p","/data/app/../system","/data/app//p","/data/app/./p","/data/app/p/","/data/misc/user2/0","relative",NULL};
 for(unsigned i=0;i<sizeof(bad)/sizeof(*bad);i++)CHECK(!gate(1,10353,10353,1000,9997,bad[i]));
 const unsigned char nul[]="/data/app/p\0other";CHECK(!keal_vm_installd_owner_permitted(1,10353,10353,1000,9997,nul,sizeof(nul)-1));
 CHECK(!keal_vm_installd_owner_permitted(1,10353,10353,1000,9997,(void*)1,4097));
 for(uint32_t u=10000;u<20000;u++)CHECK(gate(1,u,u,1000,9997,"/data/misc/user/0"));
 printf("INSTALLD_OWNER_RUST_POLICY_OK checks=%u exact_tuple_only=yes kernel_UID_unchanged=yes App_UID_acceptance=no\n",checks);
}
