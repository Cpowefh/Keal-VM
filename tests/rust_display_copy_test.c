#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
extern int keal_vm_copy_rgba_rows(const unsigned char*,size_t,unsigned char*,size_t,uint32_t,uint32_t,uint32_t);
int main(void){unsigned checks=0;unsigned char input[2048],output[2050];for(unsigned i=0;i<sizeof(input);i++)input[i]=(unsigned char)i;
 for(unsigned width=1;width<=16;width++)for(unsigned height=1;height<=8;height++)for(unsigned pad=0;pad<5;pad++){
  unsigned stride=width+pad;size_t source=((height-1)*stride+width)*4,target=width*height*4;memset(output,0xa5,sizeof(output));
  assert(!keal_vm_copy_rgba_rows(input,source,output+1,target,width,height,stride));for(unsigned y=0;y<height;y++)assert(!memcmp(input+y*stride*4,output+1+y*width*4,width*4));assert(output[0]==0xa5&&output[target+1]==0xa5);checks++;
  assert(keal_vm_copy_rgba_rows(input,source-1,output+1,target,width,height,stride)==22);checks++;
  assert(keal_vm_copy_rgba_rows(input,source,output+1,target-1,width,height,stride)==22);checks++;
 }
 assert(keal_vm_copy_rgba_rows(input,sizeof(input),input,sizeof(input),1,1,1)==22);checks++;
 assert(keal_vm_copy_rgba_rows(NULL,4,output,4,1,1,1)==22);checks++;
 assert(keal_vm_copy_rgba_rows(input,4,output,4,0,1,1)==22);checks++;
 assert(keal_vm_copy_rgba_rows(input,4,output,4,1,1,0)==22);checks++;
 assert(keal_vm_copy_rgba_rows(input,4,output,4,4097,1,4097)==22);checks++;
 printf("RUST_DISPLAY_COPY_OK checks=%u stride_padding_exact_source_and_destination_bounds=yes overlap_refused=yes canaries_preserved=yes GPU_claim=no\n",checks);return 0;}
