/* Original bounded-memory installer for the full boot asset.
 * Deliberately separate from the known-good small-runtime installer.
 * Accepts checked USTAR regular files/directories only, with fd-relative,
 * no-follow creation. It never allocates an entire decompressed filesystem.
 */
#define _GNU_SOURCE 1
#include <jni.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>

extern _Atomic int keal_vm_boot_cancel;
/* ABI-only ingress checks (DIR/stat/zlib) stay in C. The streaming parser,
 * path traversal, bounded copying and owned descriptors are in no_std Rust. */
int keal_vm_unpack_cancelled(void){return atomic_load(&keal_vm_boot_cancel);}
extern int keal_vm_decode_boot_archive(int root,gzFile file,const unsigned char footer[8]);
int boot_unpack_archive(const char *archive,const char *destination) {
    int root=open(destination,O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);
    if(root<0)return -1;
    int scan_fd=dup(root);if(scan_fd<0){int saved=errno;close(root);errno=saved;return -1;}
    DIR *check=fdopendir(scan_fd);if(!check){int saved=errno;close(scan_fd);close(root);errno=saved;return -1;}
    struct dirent *entry;int empty=1;
    while((entry=readdir(check)))if(strcmp(entry->d_name,".")&&strcmp(entry->d_name,"..")){empty=0;break;}
    closedir(check);if(!empty){close(root);errno=EEXIST;return -1;}
    int input=open(archive,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);struct stat source;
    if(input<0){close(root);return -1;}
    unsigned char magic[2];ssize_t nmagic;do{nmagic=read(input,magic,2);}while(nmagic<0&&errno==EINTR);
    if(fstat(input,&source)||!S_ISREG(source.st_mode)||nmagic!=2||magic[0]!=0x1f||magic[1]!=0x8b||lseek(input,0,SEEK_SET)<0){close(input);close(root);errno=EINVAL;return -1;}
    unsigned char footer[8];
    if(source.st_size<18||pread(input,footer,8,source.st_size-8)!=8){close(input);close(root);errno=EINVAL;return -1;}
    gzFile gz=gzdopen(input,"rb");if(!gz){close(input);close(root);return -1;}
    /* Both handles transfer to Rust; it closes them on success and failure. */
    return keal_vm_decode_boot_archive(root,gz,footer);
}

JNIEXPORT jint JNICALL Java_keal_vm_GuestRuntime_nativeUnpackBootArchive(JNIEnv *env,jobject self,jstring archive,jstring destination) {
    (void)self;
    const char *a=(*env)->GetStringUTFChars(env,archive,NULL);if(!a)return -1;
    const char *d=(*env)->GetStringUTFChars(env,destination,NULL);if(!d){(*env)->ReleaseStringUTFChars(env,archive,a);return -1;}
    int result=boot_unpack_archive(a,d);
    (*env)->ReleaseStringUTFChars(env,destination,d);(*env)->ReleaseStringUTFChars(env,archive,a);return result;
}
