/* Private software composer process. Never contacts the host ServiceManager.
 * Deliberately experimental: UNKNOWN_TRANSACTION metadata does NOT claim a
 * stable hardware interface version/hash. Service readiness means registration
 * only; it is not SurfaceFlinger, frame, desktop or Android boot readiness. */
#define _GNU_SOURCE 1
#include "guest_composer_aidl.h"
#include <android/binder_status.h>
#include <dlfcn.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
int main(void) {
 setvbuf(stdout,NULL,_IONBF,0);setvbuf(stderr,NULL,_IONBF,0);
 const char *enable=getenv("KEAL_VM_COMPOSER_SERVICE_EXPERIMENT");
 if(!enable||strcmp(enable,"1")){fprintf(stderr,"COMPOSER_SERVICE_DISABLED\n");return 2;}
 AIBinder *composer=guest_composer_aidl_create_for_test();
 if(!composer){fprintf(stderr,"COMPOSER_SERVICE_BACKEND_FAILED errno=%d\n",errno);return 3;}
 void *ndk=dlopen("libbinder_ndk.so",RTLD_NOW|RTLD_LOCAL);
 bool (*threads)(uint32_t)=ndk?(void*)dlsym(ndk,"ABinderProcess_setThreadPoolMaxThreadCount"):NULL;
 void (*start)(void)=ndk?(void*)dlsym(ndk,"ABinderProcess_startThreadPool"):NULL;
 void (*join)(void)=ndk?(void*)dlsym(ndk,"ABinderProcess_joinThreadPool"):NULL;
 binder_status_t (*add)(AIBinder*,const char*)=ndk?(void*)dlsym(ndk,"AServiceManager_addService"):NULL;
 if(!threads||!start||!join||!add||!threads(4)){AIBinder_decStrong(composer);return 4;}
 start();binder_status_t status=add(composer,"android.hardware.graphics.composer3.IComposer/default");
 if(status){fprintf(stderr,"COMPOSER_SERVICE_REGISTER_FAILED status=%d\n",status);AIBinder_decStrong(composer);return 5;}
 printf("COMPOSER_PRIVATE_SERVICE_REGISTERED pid=%d uid=%d backend=original_HWC2On1 host_binder=no stable_conformance=unclaimed desktop_verified=no\n",getpid(),getuid());
 join();AIBinder_decStrong(composer);return 0;
}
