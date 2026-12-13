/* Original Keal-VM minimal, READ-ONLY SystemProperties JNI bridge.
 * Preloaded only into the exec-ed guest VM, never into the host app.
 * This is not libandroid_runtime and does not provide Android system services. */
#include <jni.h>
#include <stdio.h>
#include <stdlib.h>
#include <dlfcn.h>
#include <unistd.h>
#include "guest_property_store.h"

static guest_property_store properties;

static const guest_property *lookup(JNIEnv *env, jstring key) {
    if (!key) {
        jclass npe = (*env)->FindClass(env, "java/lang/NullPointerException");
        if (npe) (*env)->ThrowNew(env, npe, "SystemProperties key is null");
        return NULL;
    }
    const char *chars = (*env)->GetStringUTFChars(env, key, NULL);
    if (!chars) return NULL;
    const guest_property *p = guest_property_find(&properties, chars);
    (*env)->ReleaseStringUTFChars(env, key, chars);
    return p;
}
static jstring get_string(JNIEnv *env, jclass klass, jstring key, jstring fallback) {
    (void)klass;
    const guest_property *p = lookup(env, key);
    if ((*env)->ExceptionCheck(env)) return NULL;
    if (p && p->value[0]) return (*env)->NewStringUTF(env, p->value);
    return fallback ? fallback : (*env)->NewStringUTF(env, "");
}
static jint get_int(JNIEnv *env, jclass klass, jstring key, jint fallback) {
    (void)klass;
    return guest_property_int(lookup(env, key), fallback);
}
static jlong get_long(JNIEnv *env, jclass klass, jstring key, jlong fallback) {
    (void)klass;
    return guest_property_long(lookup(env, key), fallback);
}
static jboolean get_boolean(JNIEnv *env, jclass klass, jstring key, jboolean fallback) {
    (void)klass;
    return guest_property_boolean(lookup(env, key), fallback) ? JNI_TRUE : JNI_FALSE;
}

static int install_property_natives(JNIEnv *env) {
    if (!env) return JNI_ERR;
    char error[512];
    const char *root = getenv("KEAL_VM_GUEST_ROOT");
    if (guest_properties_load(&properties, root, error, sizeof(error))) {
        fprintf(stderr, "GUEST_PROP_ERROR %s\n", error);
        fflush(stderr);
        return JNI_ERR;
    }
    const guest_property *sdk = guest_property_find(&properties, "ro.build.version.sdk");
    if (!sdk || !sdk->value[0]) {
        fprintf(stderr, "GUEST_PROP_ERROR SDK property absent; no host fallback\n");
        guest_properties_free(&properties);
        fflush(stderr);
        return JNI_ERR;
    }
    jclass klass = (*env)->FindClass(env, "android/os/SystemProperties");
    if (!klass) { guest_properties_free(&properties); return JNI_ERR; }
    JNINativeMethod methods[] = {
        {"native_get", "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;", (void *)get_string},
        {"native_get_int", "(Ljava/lang/String;I)I", (void *)get_int},
        {"native_get_long", "(Ljava/lang/String;J)J", (void *)get_long},
        {"native_get_boolean", "(Ljava/lang/String;Z)Z", (void *)get_boolean},
    };
    if ((*env)->RegisterNatives(env, klass, methods, sizeof(methods) / sizeof(methods[0])) != JNI_OK) {
        fprintf(stderr, "GUEST_PROP_ERROR native registration failed\n");
        guest_properties_free(&properties);
        fflush(stderr);
        return JNI_ERR;
    }
    fprintf(stderr, "GUEST_PROP_SOURCE key=ro.build.version.sdk value=%s file=%s line=%u\n",
            sdk->value, sdk->source, sdk->line);
    fprintf(stderr, "GUEST_FRAMEWORK_JNI_READY mode=read-only-file-snapshot methods=4 files=%zu properties=%zu aliases=%zu host_fallback=disabled\n",
            properties.files, properties.count, properties.aliases);
    fflush(stderr);
    return JNI_OK;
}

/* The original dalvikvm imports this invocation API from libnativehelper.
 * Forward to the real guest provider, then register our four read-only
 * methods only AFTER the real ART VM has been created successfully. */
JNIEXPORT jint JNICALL JNI_CreateJavaVM(JavaVM **vm, JNIEnv **environment, void *arguments) {
    jint (*real_create)(JavaVM **, JNIEnv **, void *) =
            (jint (*)(JavaVM **, JNIEnv **, void *))dlsym(RTLD_NEXT, "JNI_CreateJavaVM");
    if (!real_create || (void *)real_create == (void *)JNI_CreateJavaVM) {
        fprintf(stderr, "GUEST_PROP_ERROR original guest JNI_CreateJavaVM unavailable\n");
        fflush(stderr);
        _exit(125);
    }
    Dl_info provider = {0};
    dladdr((void *)real_create, &provider);
    fprintf(stderr, "GUEST_JNI_CREATE_VM provider=%s\n", provider.dli_fname ? provider.dli_fname : "UNKNOWN");
    jint result = real_create(vm, environment, arguments);
    if (result != JNI_OK) return result;
    JNIEnv *env = environment ? (JNIEnv *)*environment : NULL;
    if (install_property_natives(env) != JNI_OK) {
        if (env && (*env)->ExceptionCheck(env)) (*env)->ExceptionDescribe(env);
        fprintf(stderr, "GUEST_PROP_ERROR bootstrap registration failed; stopping this guest process\n");
        fflush(stderr);
        _exit(125);
    }
    return result;
}
