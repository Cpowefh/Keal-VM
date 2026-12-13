#ifndef KEAL_VM_HOST_DISPLAY_H
#define KEAL_VM_HOST_DISPLAY_H
#include <stddef.h>
int vm_display_start(const char *socket_name,const char *token,const char *logs);
void vm_display_stop(void);
void vm_display_report(char *out,size_t cap);
#endif
