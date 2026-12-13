// Keal-VM - JNI bridge: 宿主 Java 层 <-> C 客体运行时
#include <jni.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>

#include "vm_guest.h"
#include "vm_paths.h"
#include "vm_props.h"

/* 阶段 2：guest shim 状态接口 */
extern int guest_shim_state(char *last_from, size_t from_cap,
                            char *last_to, size_t to_cap);

static JavaVM *g_vm = NULL;
static jobject g_callback = NULL;
static jmethodID g_onLog = NULL;

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM *vm, void *reserved) {
    g_vm = vm;
    return JNI_VERSION_1_6;
}

static void log_to_java(const char *line) {
    if (!g_vm || !g_callback || !g_onLog) return;
    JNIEnv *env = NULL;
    int attached = 0;
    if ((*g_vm)->GetEnv(g_vm, (void **)&env, JNI_VERSION_1_6) != JNI_OK) {
        if ((*g_vm)->AttachCurrentThread(g_vm, &env, NULL) != JNI_OK) return;
        attached = 1;
    }
    jstring s = (*env)->NewStringUTF(env, line);
    (*env)->CallVoidMethod(env, g_callback, g_onLog, s);
    (*env)->DeleteLocalRef(env, s);
    if (attached) (*g_vm)->DetachCurrentThread(g_vm);
}

JNIEXPORT jint JNICALL
Java_keal_vm_GuestRuntime_nativeBoot(JNIEnv *env, jobject thiz,
                                               jstring rootfs, jstring stateRoot,
                                               jstring propFile, jobject cb) {
    const char *c_rootfs = (*env)->GetStringUTFChars(env, rootfs, NULL);
    const char *c_state = (*env)->GetStringUTFChars(env, stateRoot, NULL);
    const char *c_prop = propFile ? (*env)->GetStringUTFChars(env, propFile, NULL) : NULL;

    g_callback = (*env)->NewGlobalRef(env, cb);
    if (cb) {
        jclass cls = (*env)->GetObjectClass(env, cb);
        g_onLog = (*env)->GetMethodID(env, cls, "onLog", "(Ljava/lang/String;)V");
    }

    /* 显式初始化路径映射（shim 仅在客体子进程中激活，宿主进程不受影响）。 */
    vm_paths_init(c_rootfs, c_rootfs, c_state);

    vm_guest_cfg_t cfg = { c_rootfs, c_state, c_prop, log_to_java };
    int rc = vm_guest_boot(&cfg);

    (*env)->ReleaseStringUTFChars(env, rootfs, c_rootfs);
    (*env)->ReleaseStringUTFChars(env, stateRoot, c_state);
    if (c_prop) (*env)->ReleaseStringUTFChars(env, propFile, c_prop);
    return rc;
}

JNIEXPORT void JNICALL
Java_keal_vm_GuestRuntime_nativeShutdown(JNIEnv *env, jobject thiz) {
    vm_guest_shutdown();
    if (g_callback) { (*env)->DeleteGlobalRef(env, g_callback); g_callback = NULL; }
}

JNIEXPORT jint JNICALL
Java_keal_vm_GuestRuntime_nativeProcCount(JNIEnv *env, jobject thiz) {
    return vm_guest_proc_count();
}

JNIEXPORT jstring JNICALL
Java_keal_vm_GuestRuntime_nativeMapPath(JNIEnv *env, jobject thiz, jstring guestPath) {
    const char *p = (*env)->GetStringUTFChars(env, guestPath, NULL);
    char out[2048];
    jstring ret;
    /* 自检：临时按客体视角计算映射结果（宿主进程平时不重定向） */
    int was_guest = vm_paths_is_guest_process();
    if (!was_guest) vm_paths_mark_guest_process();
    if (vm_paths_map(p, out, sizeof(out)) == 0) {
        ret = (*env)->NewStringUTF(env, out);
    } else {
        ret = (*env)->NewStringUTF(env, "");
    }
    if (!was_guest) vm_paths_unmark_guest_process();
    (*env)->ReleaseStringUTFChars(env, guestPath, p);
    return ret;
}

JNIEXPORT jstring JNICALL
Java_keal_vm_GuestRuntime_nativeGetProp(JNIEnv *env, jobject thiz, jstring key) {
    const char *k = (*env)->GetStringUTFChars(env, key, NULL);
    const char *v = vm_props_get(k);
    jstring ret = (*env)->NewStringUTF(env, v ? v : "");
    (*env)->ReleaseStringUTFChars(env, key, k);
    return ret;
}

JNIEXPORT jstring JNICALL
Java_keal_vm_GuestRuntime_nativeShimState(JNIEnv *env, jobject thiz) {
    char from[4096] = {0}, to[4096] = {0};
    int before = guest_shim_state(from, sizeof(from), to, sizeof(to));

    /* 主动通过 libc API 访问一个客体路径，检验 interpose 是否生效。
     * 临时标记当前线程为客体模式，测完立即恢复，避免影响宿主 App。 */
    vm_paths_mark_guest_process();
    const char *probe = "/system/bin/sh";
    FILE *f = fopen(probe, "r");   /* 若 shim 生效，实际打开 rootfs/system/bin/sh */
    if (f) fclose(f);
    struct stat sb;
    stat(probe, &sb);
    vm_paths_unmark_guest_process();

    int after = guest_shim_state(from, sizeof(from), to, sizeof(to));
    char out[8192];
    snprintf(out, sizeof(out),
             "interpose_count=%d -> %d\nlast_guest=%s\nlast_host=%s\n%s",
             before, after, from, to,
             after > before ? "STATUS: SHIM ACTIVE" : "STATUS: SHIM INACTIVE");
    return (*env)->NewStringUTF(env, out);
}
