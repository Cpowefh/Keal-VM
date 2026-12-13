/* Original Keal-VM SystemClock bridge. Guest VM only; never a host library.
 * The four pinned guest methods are @CriticalNative ()J: they take no JNI
 * environment or class arguments. */
#define _GNU_SOURCE 1
#include <jni.h>
#include <dlfcn.h>
#include <stdio.h>
#include <unistd.h>
#include "guest_clock_source.h"

static jlong value_or_stop(guest_clock_kind kind, int nanos) {
    int64_t value;
    int failed = nanos ? guest_clock_read_ns(kind, &value) : guest_clock_read_ms(kind, &value);
    if (failed) {
        /* Critical-native error path: no JNI, locks or allocations, no fake zero. */
        static const char message[] = "GUEST_CLOCK_ERROR kernel clock read failed; refusing fabricated time\n";
        (void)write(STDERR_FILENO, message, sizeof(message) - 1);
        _exit(124);
    }
    return (jlong)value;
}
static jlong uptime_millis(void) { return value_or_stop(GUEST_CLOCK_UPTIME, 0); }
static jlong elapsed_millis(void) { return value_or_stop(GUEST_CLOCK_ELAPSED, 0); }
static jlong elapsed_nanos(void) { return value_or_stop(GUEST_CLOCK_ELAPSED, 1); }
static jlong thread_millis(void) { return value_or_stop(GUEST_CLOCK_THREAD_CPU, 0); }

static int install_clock_natives(JNIEnv *env) {
    if (!env) return JNI_ERR;
    jclass klass = (*env)->FindClass(env, "android/os/SystemClock");
    if (!klass) return JNI_ERR;
    JNINativeMethod methods[] = {
        {"uptimeMillis", "()J", (void *)uptime_millis},
        {"elapsedRealtime", "()J", (void *)elapsed_millis},
        {"elapsedRealtimeNanos", "()J", (void *)elapsed_nanos},
        {"currentThreadTimeMillis", "()J", (void *)thread_millis},
    };
    if ((*env)->RegisterNatives(env, klass, methods, sizeof(methods) / sizeof(methods[0])) != JNI_OK)
        return JNI_ERR;
    fprintf(stderr, "GUEST_CLOCK_JNI_READY methods=4 abi=CriticalNative uptime=CLOCK_MONOTONIC elapsed=CLOCK_BOOTTIME cpu=CLOCK_THREAD_CPUTIME_ID\n");
    fflush(stderr);
    return JNI_OK;
}

/* Chain to the UNCHANGED v7 property bridge, which in turn forwards to the
 * original guest invocation API. Each layer calls its actual next provider once. */
JNIEXPORT jint JNICALL JNI_CreateJavaVM(JavaVM **vm, JNIEnv **environment, void *arguments) {
    jint (*next_create)(JavaVM **, JNIEnv **, void *) =
            (jint (*)(JavaVM **, JNIEnv **, void *))dlsym(RTLD_NEXT, "JNI_CreateJavaVM");
    if (!next_create || (void *)next_create == (void *)JNI_CreateJavaVM) {
        fprintf(stderr, "GUEST_CLOCK_ERROR original invocation chain unavailable\n");
        fflush(stderr);
        _exit(125);
    }
    Dl_info provider = {0};
    dladdr((void *)next_create, &provider);
    fprintf(stderr, "GUEST_CLOCK_CREATE_VM provider=%s\n", provider.dli_fname ? provider.dli_fname : "UNKNOWN");
    jint result = next_create(vm, environment, arguments);
    if (result != JNI_OK) return result;
    JNIEnv *env = environment ? *environment : NULL;
    if (install_clock_natives(env) != JNI_OK) {
        if (env && (*env)->ExceptionCheck(env)) (*env)->ExceptionDescribe(env);
        fprintf(stderr, "GUEST_CLOCK_ERROR SystemClock registration failed\n");
        fflush(stderr);
        _exit(125);
    }
    return result;
}
