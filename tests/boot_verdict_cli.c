/* Development classifier over raw captured evidence, never launches a guest. */
#define _GNU_SOURCE 1
#include <stdio.h>
#include <string.h>
#include "../host-app/src/main/cpp/vm_boot.c"
int main(int argc,char **argv){
 if(argc!=2)return 2;
 boot_child ended={0};
 puts(verdict(ended,argv[1]));
 return 0;
}
