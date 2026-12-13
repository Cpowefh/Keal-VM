/*
 * JNI 桥：阶段 3 客体 ELF 自检
 * 探测 rootfs 里的 bootstrap linker + servicemanager，
 * 设置客体环境后用客体 linker 执行 ELF。
 */
#include <jni.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>

#include "vm_elf.h"
#include "vm_paths.h"

JNIEXPORT jstring JNICALL
Java_keal_vm_GuestRuntime_nativeElfCheck(JNIEnv *env, jobject thiz,
                                                    jstring rootfsPath) {
    const char *root = (*env)->GetStringUTFChars(env, rootfsPath, NULL);
    char out[4096];
    int n = 0;

    static const char *kLinkers[] = {
        "/system/bin/bootstrap/linker64",
        "/system/bin/linker64",
        NULL
    };
    static const char *kElfs[] = {
        "/system/bin/servicemanager",
        "/system/bin/sh",
        NULL
    };

    n += snprintf(out + n, sizeof(out) - n, "=== 客体 ELF 探测（阶段 3）===\n");
    n += snprintf(out + n, sizeof(out) - n, "rootfs=%s\n", root);

    const char *linker = NULL, *elf = NULL;
    char full[2048], desc[128];
    for (int i = 0; kLinkers[i]; i++) {
        snprintf(full, sizeof(full), "%s%s", root, kLinkers[i]);
        if (vm_elf_check(full, desc, sizeof(desc)) == 0) {
            linker = kLinkers[i];
            n += snprintf(out + n, sizeof(out) - n, "linker: %s [%s] OK\n", kLinkers[i], desc);
            break;
        }
    }
    if (!linker) n += snprintf(out + n, sizeof(out) - n, "linker: NOT FOUND\n");
    for (int i = 0; kElfs[i]; i++) {
        snprintf(full, sizeof(full), "%s%s", root, kElfs[i]);
        if (vm_elf_check(full, desc, sizeof(desc)) == 0) {
            elf = kElfs[i];
            n += snprintf(out + n, sizeof(out) - n, "elf: %s [%s] OK\n", kElfs[i], desc);
            break;
        }
    }
    if (!elf) n += snprintf(out + n, sizeof(out) - n, "elf: NOT FOUND\n");

    if (linker && elf) {
        char lp[2048], ep[2048], libpath[4096], vmroot[2048], vmstate[2048];
        snprintf(lp, sizeof(lp), "%s%s", root, linker);
        snprintf(ep, sizeof(ep), "%s%s", root, elf);
        snprintf(libpath, sizeof(libpath),
                 "LD_LIBRARY_PATH=%s/system/lib64/bootstrap:%s/system/lib64", root, root);
        snprintf(vmroot, sizeof(vmroot), "VM_ROOTFS=%s", root);
        snprintf(vmstate, sizeof(vmstate), "VM_STATE_ROOT=%s/state", root);
        /* putenv 要求字符串生命周期持久，必须用静态缓冲 */
        static char s_libpath[4096], s_vmroot[2048], s_vmstate[2048];
        snprintf(s_libpath, sizeof(s_libpath), "%s", libpath);
        snprintf(s_vmroot, sizeof(s_vmroot), "%s", vmroot);
        snprintf(s_vmstate, sizeof(s_vmstate), "%s", vmstate);
        setenv("LD_LIBRARY_PATH", s_libpath, 1);
        setenv("VM_ROOTFS", s_vmroot, 1);
        setenv("VM_STATE_ROOT", s_vmstate, 1);

        vm_elf_cfg_t cfg = { elf, lp, ep, NULL };
        pid_t pid;
        int rc = vm_elf_exec(&cfg, &pid);
        if (rc == 0) {
            int st = 0;
            pid_t r = waitpid(pid, &st, WNOHANG);
            n += snprintf(out + n, sizeof(out) - n,
                          "exec: pid=%d wait=%d status=0x%x\n", pid, r, st);
            kill(pid, SIGKILL);
            waitpid(pid, &st, 0);
            n += snprintf(out + n, sizeof(out) - n,
                          "STATUS: GUEST ELF LAUNCHED (客体 linker 已加载 ELF)\n");
        } else {
            n += snprintf(out + n, sizeof(out) - n, "exec failed: rc=%d\n", rc);
        }
    } else {
        n += snprintf(out + n, sizeof(out) - n, "STATUS: rootfs 未就绪（先点启动客体）\n");
    }
    (*env)->ReleaseStringUTFChars(env, rootfsPath, root);
    return (*env)->NewStringUTF(env, out);
}
