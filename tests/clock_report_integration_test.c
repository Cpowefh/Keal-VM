/* Host JNI shim: exercise the real launcher/report with packaged guest ELFs.
 * This does not simulate the installed Android app's SELinux/linker environment.
 */
#include "../host-app/src/main/cpp/vm_art.c"
#include <assert.h>
#include <sys/resource.h>

static const char *JNICALL test_chars(JNIEnv *env, jstring text, jboolean *copy) {
    (void)env;
    if (copy) *copy = JNI_FALSE;
    return (const char *)text;
}
static void JNICALL test_release(JNIEnv *env, jstring text, const char *chars) {
    (void)env; (void)text; (void)chars;
}
static jstring JNICALL test_string(JNIEnv *env, const char *text) {
    (void)env;
    return (jstring)strdup(text);
}

int main(int argc, char **argv) {
    assert(argc == 4);
    struct rlimit no_core = {0, 0};
    setrlimit(RLIMIT_CORE, &no_core);
    struct JNINativeInterface_ functions = {
        .GetStringUTFChars = test_chars,
        .ReleaseStringUTFChars = test_release,
        .NewStringUTF = test_string,
    };
    JNIEnv env = &functions;
    jstring value = Java_keal_vm_GuestRuntime_nativeClockTest(&env, NULL,
            (jstring)argv[1], (jstring)argv[2], (jstring)argv[3]);
    assert(value != NULL);
    const char *report = (const char *)value;
    puts(report);
    assert(strstr(report, "build=20261213-keal-vm-boot-v1"));
    assert(strstr(report, "==> CLOCK_SMOKE_TEST PASSED"));
    assert(strstr(report, "CLOCK_SPEC_VERIFIED"));
    assert(strstr(report, "CLOCK_MONOTONIC_OK"));
    assert(strstr(report, "CLOCK_UNITS_OK"));
    assert(strstr(report, "CLOCK_SLEEP_OK"));
    assert(strstr(report, "CLOCK_THREAD_CPU_OK"));
    assert(strstr(report, "HELLO_GUEST_CLOCK_OK"));
    assert(strstr(report, "GUEST_CLOCK_JNI_READY"));
    assert(strstr(report, "guest=present system=present art=present"));
    assert(strstr(report, "outside=0"));
    assert(!strstr(report, "==> CLOCK_SMOKE_TEST FAILED"));
    free((void *)value);
    puts("PASS: actual guest SystemClock CriticalNative calls, monotonic/unit/sleep/thread-CPU checks and exit0 with exact clock marker");
    return 0;
}
