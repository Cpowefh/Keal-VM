/* C ABI tests for checked Rust path/display code. No Android boot claims. */
#define _GNU_SOURCE 1
#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../host-app/src/main/cpp/guest_display_protocol.h"
extern int keal_vm_normalize_path(const char *,size_t,char *,size_t);
extern uint32_t keal_vm_native_core_abi_version(void);
static unsigned checks;
#define CHECK(x) do{checks++;assert(x);}while(0)
int main(void){
 CHECK(keal_vm_native_core_abi_version()==2);
 struct {unsigned char before[16];char out[128];unsigned char after[16];} s;
 const struct {const char *input,*output;int error;} cases[]={
  {"/","/",0},{"//a///b/./c/","/a/b/c",0},{"/a/b/../c","/a/c",0},
  {"/a/..","/",0},{"/../x",NULL,EACCES},{"relative",NULL,EINVAL},
  {"/a/b/../../..",NULL,EACCES},{"/a/.././b/","/b",0}
 };
 for(unsigned i=0;i<sizeof(cases)/sizeof(*cases);i++){
  memset(&s,0xa5,sizeof(s));errno=0;
  int result=keal_vm_normalize_path(cases[i].input,strlen(cases[i].input),s.out,sizeof(s.out));
  if(cases[i].error)CHECK(result==-1&&errno==cases[i].error);
  else CHECK(!result&&!strcmp(s.out,cases[i].output));
  for(unsigned j=0;j<16;j++)CHECK(s.before[j]==0xa5&&s.after[j]==0xa5);
 }
 for(size_t cap=0;cap<16;cap++){
  memset(&s,0xa5,sizeof(s));errno=0;int rc=keal_vm_normalize_path("/abcdef/ghijkl",14,s.out,cap);
  if(cap<15)CHECK(rc==-1&&errno==ENAMETOOLONG);
  else CHECK(rc==0&&!strcmp(s.out,"/abcdef/ghijkl"));
  for(size_t j=cap;j<sizeof(s.out);j++)CHECK((unsigned char)s.out[j]==0xa5);
 }
 CHECK(keal_vm_normalize_path(NULL,0,s.out,sizeof(s.out))==-1);
 CHECK(keal_vm_normalize_path("/",1,NULL,0)==-1);
 struct vm_display_frame good={.magic=VM_DISPLAY_MAGIC,.version=1,.width=3,.height=2,.stride=4,.format=1,.sequence=1,.offset=4,.bytes=44};
 CHECK(sizeof(good)==80&&vm_display_dimensions(&good));CHECK(!vm_display_dimensions(NULL));
 for(unsigned i=0;i<15;i++){
  struct vm_display_frame f=good;
  switch(i){case 0:f.width=0;break;case 1:f.height=0;break;case 2:f.width=4097;break;case 3:f.height=4097;break;case 4:f.stride=8193;break;case 5:f.stride=2;break;case 6:f.sequence=0;break;case 7:f.bytes=7;break;case 8:f.offset=UINT64_MAX;break;case 9:f.bytes=UINT64_MAX;break;case 10:f.format=5;break;case 11:f.magic=0;break;case 12:f.version=2;break;case 13:f.offset=VM_DISPLAY_MAX_BYTES;break;case 14:f.offset=VM_DISPLAY_MAX_BYTES-43;break;}
  CHECK(!vm_display_dimensions(&f));
 }
 good.width=4096;good.height=4096;good.stride=4096;good.offset=0;good.bytes=VM_DISPLAY_MAX_BYTES;
 CHECK(vm_display_dimensions(&good));good.stride=8192;CHECK(!vm_display_dimensions(&good));
 printf("RUST_MEMORY_BOUNDARY_OK checks=%u bounded_output_canaries=yes display_overflow_checks=yes\n",checks);
 return 0;
}
