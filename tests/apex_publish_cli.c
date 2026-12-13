#include <stdio.h>
extern int keal_vm_publish_noreplace(const char*,const char*);
int main(int argc,char **argv){
    if(argc!=3)return 2;
    int error=keal_vm_publish_noreplace(argv[1],argv[2]);
    printf("errno=%d\n",error);fflush(stdout);
    return 0;
}
