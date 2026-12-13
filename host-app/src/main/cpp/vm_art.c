/*
 * Keal-VM: independent ART smoke test. Run installed guest ELF files with an
 * explicit guest-only environment; report dependency resolution before the VM.
 * A successful test requires BOTH exit(0) and HELLO_GUEST_ART_OK on stdout.
 */
#include <jni.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <signal.h>
#include <limits.h>
#include <errno.h>
#include <time.h>

extern char **environ;

#define REPORT_CAP 24576
#define ENV_CAP 24
#define ENV_VALUE_CAP 12288

static const char *const kGuestLibs[] = {
    "/apex/com.android.art/lib64",
    "/apex/com.android.runtime/lib64/bionic",
    "/apex/com.android.os.statsd/lib64",
    "/apex/com.android.i18n/lib64",
    "/apex/com.android.conscrypt/lib64",
    "/system/lib64/bootstrap",
    "/system/lib64",
    NULL
};

/* These are real dex-bearing core jars, not framework stubs or partial images. */
static const char *const kCoreJars[] = {
    "/apex/com.android.art/javalib/core-oj.jar",
    "/apex/com.android.art/javalib/core-libart.jar",
    "/apex/com.android.art/javalib/okhttp.jar",
    "/apex/com.android.art/javalib/bouncycastle.jar",
    "/apex/com.android.art/javalib/apache-xml.jar",
    "/apex/com.android.conscrypt/javalib/conscrypt.jar",
    "/apex/com.android.i18n/javalib/core-icu4j.jar",
    NULL
};

typedef struct {
    pid_t pid;
    int status;
    int valid;
    int timed_out;
    int timeout_kill_sent;
    int error;
} child_result;

static void reportf(char *out, size_t cap, const char *format, ...) {
    size_t used = strlen(out);
    if (used >= cap - 1) return;
    va_list ap;
    va_start(ap, format);
    vsnprintf(out + used, cap - used, format, ap);
    va_end(ap);
}

static int add_path(char *out, size_t cap, const char *prefix, const char *suffix) {
    size_t used = strlen(out);
    size_t needed = strlen(prefix) + strlen(suffix) + (used ? 1 : 0);
    if (used + needed >= cap) return -1;
    if (used) strcat(out, ":");
    strcat(out, prefix);
    strcat(out, suffix);
    return 0;
}

static long long monotonic_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* This config only affects the separately exec-ed guest linker, never the
 * Android host app's loader. All exported aliases lead back to guest paths. */
static int write_guest_linker_config(const char *file, const char *root,
                                      const char *libdir, const char *cache,
                                      const char *libpath) {
    const char *paths[] = {root, libdir, cache, NULL};
    for (int i = 0; paths[i]; ++i) {
        if (paths[i][0] != '/' || strpbrk(paths[i], "\r\n:#")) {
            errno = EINVAL;
            return -1;
        }
    }
    char root_real[PATH_MAX], lib_real[PATH_MAX], cache_real[PATH_MAX];
    if (!realpath(root, root_real) || !realpath(libdir, lib_real) ||
        !realpath(cache, cache_real)) return -1;
    int fd = open(file, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) return -1;
    FILE *f = fdopen(fd, "w");
    if (!f) { int e = errno; close(fd); errno = e; return -1; }
    /* Do not map '/' here: AOSP removes trailing '/' and rejects an empty
     * mapping. The actual executable directory is resolved by the parser. */
    fprintf(f, "# Keal-VM standalone ART guest-only linker profile\n"
               "dir.keal_vm = %s\n[keal_vm]\n"
               "additional.namespaces = keal_vm_guest,system,com_android_art,com_android_i18n,"
               "com_android_conscrypt,com_android_runtime\n"
               "namespace.default.isolated = true\n"
               "namespace.default.visible = true\n"
               "namespace.default.search.paths = %s\n"
               "namespace.default.permitted.paths = %s:%s:%s:%s:%s:%s\n",
            libdir, libpath, root, root_real, libdir, lib_real, cache, cache_real);
    const char *names[] = {"keal_vm_guest", "system", "com_android_art", "com_android_i18n",
                           "com_android_conscrypt", "com_android_runtime", NULL};
    for (int i = 0; names[i]; ++i) {
        fprintf(f, "namespace.%s.isolated = true\n"
                   "namespace.%s.visible = true\n"
                   "namespace.%s.permitted.paths = %s:%s:%s:%s:%s:%s\n"
                   "namespace.%s.links = default\n"
                   "namespace.%s.link.default.allow_all_shared_libs = true\n",
                names[i], names[i], names[i], root, root_real, libdir, lib_real,
                cache, cache_real, names[i], names[i]);
    }
    int failed = ferror(f);
    if (fclose(f) != 0) failed = 1;
    if (failed) { errno = EIO; return -1; }
    return 0;
}

static int copy_diagnostic_file(const char *source, const char *target) {
    FILE *in = fopen(source, "rb");
    if (!in) return -1;
    FILE *out = fopen(target, "wb");
    if (!out) { int e = errno; fclose(in); errno = e; return -1; }
    char buffer[4096];
    size_t count;
    int failed = 0;
    while ((count = fread(buffer, 1, sizeof(buffer), in)) > 0)
        if (fwrite(buffer, 1, count, out) != count) { failed = 1; break; }
    if (ferror(in)) failed = 1;
    fclose(in);
    if (fclose(out) != 0) failed = 1;
    if (failed) { errno = EIO; return -1; }
    return 0;
}

/* Never infer success from a WNOHANG return of zero; distinguish our timeout. */
static child_result run_child(const char *exe, char *const argv[], char *const envp[],
                              const char *out_file, const char *err_file, int timeout_ms) {
    child_result r = { .pid = -1 };
    int out = open(out_file, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (out < 0) { r.error = errno; return r; }
    int err = open(err_file, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (err < 0) { r.error = errno; close(out); return r; }
    long long deadline = monotonic_ms() + timeout_ms;
    r.pid = fork();
    if (r.pid == 0) {
        if (dup2(out, STDOUT_FILENO) < 0 || dup2(err, STDERR_FILENO) < 0) _exit(126);
        close(out);
        close(err);
        execve(exe, argv, envp);
        int e = errno;
        dprintf(STDERR_FILENO, "EXECVE FAILED errno=%d (%s) executable=%s\n", e, strerror(e), exe);
        _exit(127);
    }
    int fork_error = errno;
    close(out);
    close(err);
    if (r.pid < 0) { r.error = fork_error; return r; }
    for (;;) {
        pid_t w = waitpid(r.pid, &r.status, WNOHANG);
        if (w == r.pid) { r.valid = 1; return r; }
        if (w < 0) {
            if (errno == EINTR) continue;
            r.error = errno;
            return r;
        }
        if (monotonic_ms() >= deadline) {
            r.timed_out = 1;
            r.timeout_kill_sent = kill(r.pid, SIGKILL) == 0;
            do { w = waitpid(r.pid, &r.status, 0); } while (w < 0 && errno == EINTR);
            if (w == r.pid) r.valid = 1;
            else r.error = errno;
            return r;
        }
        struct timespec delay = { .tv_sec = 0, .tv_nsec = 100000000 };
        nanosleep(&delay, NULL);
    }
}

static int exited_ok(child_result r) {
    return r.valid && !r.timed_out && WIFEXITED(r.status) && WEXITSTATUS(r.status) == 0;
}

static void show_status(char *report, size_t cap, const char *label, child_result r) {
    reportf(report, cap, "%s: pid=%d ", label, (int)r.pid);
    if (r.error) reportf(report, cap, "ERROR errno=%d (%s)\n", r.error, strerror(r.error));
    else if (r.timed_out) {
        reportf(report, cap, "DEADLINE_EXCEEDED; supervisor_SIGKILL_sent=%s; ",
                r.timeout_kill_sent ? "yes" : "no");
        if (r.valid && WIFSIGNALED(r.status))
            reportf(report, cap, "wait_status=SIGNAL=%d\n", WTERMSIG(r.status));
        else if (r.valid && WIFEXITED(r.status))
            reportf(report, cap, "wait_status=EXIT=%d\n", WEXITSTATUS(r.status));
        else reportf(report, cap, "wait_status=UNKNOWN\n");
    }
    else if (!r.valid) reportf(report, cap, "UNKNOWN（未取得退出状态）\n");
    else if (WIFEXITED(r.status)) reportf(report, cap, "EXIT code=%d\n", WEXITSTATUS(r.status));
    else if (WIFSIGNALED(r.status)) reportf(report, cap, "SIGNAL=%d\n", WTERMSIG(r.status));
    else reportf(report, cap, "status=0x%x\n", r.status);
}

static void append_log(char *report, size_t cap, const char *file, size_t limit) {
    FILE *f = fopen(file, "r");
    if (!f) { reportf(report, cap, "（日志不可读 errno=%d）\n", errno); return; }
    char line[2048];
    size_t bytes = 0;
    while (fgets(line, sizeof(line), f)) {
        size_t n = strlen(line);
        if (bytes + n > limit) {
            reportf(report, cap, "\n[界面节选到此；完整日志已保存在文件]\n");
            break;
        }
        reportf(report, cap, "%s", line);
        bytes += n;
    }
    fclose(f);
}

static int has_exact_marker(const char *file, const char *marker) {
    FILE *f = fopen(file, "r");
    if (!f) return 0;
    char line[1024];
    int found = 0;
    while (fgets(line, sizeof(line), f)) {
        if (!strchr(line, '\n') && !feof(f)) {
            int ch;
            while ((ch = fgetc(f)) != EOF && ch != '\n') {}
            continue;  /* Never treat a chunk of an overlong line as a marker. */
        }
        line[strcspn(line, "\r\n")] = 0;
        if (!strcmp(line, marker)) { found = 1; break; }
    }
    fclose(f);
    return found;
}

static int has_success_marker(const char *file) {
    return has_exact_marker(file, "HELLO_GUEST_ART_OK");
}

typedef struct {
    int fatal;
    char first_error[2048];
} failure_evidence;

/* A fatal event may precede a blocked crash-dump helper. Keep the actual wait
 * result, but do not describe that sequence as an ordinary startup timeout. */
static void scan_failure_file(const char *file, failure_evidence *evidence) {
    FILE *f = fopen(file, "r");
    if (!f) return;
    char line[4096];
    int in_stack_dump = 0;
    while (fgets(line, sizeof(line), f)) {
        int aborting = strstr(line, "Runtime aborting") != NULL;
        if (aborting || strstr(line, "All threads:") || strstr(line, "Aborting thread:"))
            in_stack_dump = 1;
        int fatal_signal = strstr(line, "Fatal signal ") != NULL;
        int fatal_log = strstr(line, " F ") != NULL || !strncmp(line, "F/", 2) ||
                        strstr(line, "GUEST_DIAG_FATAL") != NULL;
        if (aborting || fatal_signal || fatal_log) evidence->fatal = 1;
        /* The nonexistent image is an intentional imageless baseline. */
        if (strstr(line, "keal_vm-no-image.art") || strstr(line, "native: #") ||
            strstr(line, "BuildId:") || strstr(line, "setting boot class path") ||
            in_stack_dump || strstr(line, "DALVIK THREADS")) continue;
        if (!evidence->first_error[0] &&
            (strstr(line, "CANNOT LINK EXECUTABLE") || strstr(line, "dlopen failed:") ||
             strstr(line, "Failed to") || strstr(line, "Check failed:") ||
             strstr(line, "GUEST_PROP_ERROR") || strstr(line, "GUEST_CLOCK_ERROR") ||
             strstr(line, " E ") || fatal_signal || fatal_log)) {
            size_t n = strcspn(line, "\r\n");
            if (n >= sizeof(evidence->first_error)) n = sizeof(evidence->first_error) - 1;
            memcpy(evidence->first_error, line, n);
            evidence->first_error[n] = 0;
        }
    }
    fclose(f);
}

static const char *smoke_verdict(child_result r, int marker, const failure_evidence *evidence) {
    int crash_exit = r.valid && WIFSIGNALED(r.status) &&
            (WTERMSIG(r.status) == SIGABRT || WTERMSIG(r.status) == SIGSEGV ||
             WTERMSIG(r.status) == SIGBUS || WTERMSIG(r.status) == SIGILL ||
             WTERMSIG(r.status) == SIGFPE);
    if (evidence->fatal || crash_exit) return "FAILED_FATAL";
    if (exited_ok(r) && marker) return "PASSED";
    if (r.timed_out) return "TIMEOUT";
    return "FAILED";
}

static const char *framework_verdict(child_result r, const char *output,
                                      const failure_evidence *evidence) {
    int complete = has_exact_marker(output, "HELLO_GUEST_FRAMEWORK_OK") &&
            has_exact_marker(output, "FRAMEWORK_SYSTEM_PROPERTIES_JNI_OK") &&
            has_exact_marker(output, "FRAMEWORK_PROPERTY_TYPES_OK") &&
            has_exact_marker(output, "FRAMEWORK_BUILD_SDK=35");
    const char *base = smoke_verdict(r, complete, evidence);
    if (strcmp(base, "FAILED") || !r.valid || !WIFEXITED(r.status)) return base;
    int code = WEXITSTATUS(r.status);
    if (code == 20 && has_exact_marker(output, "FRAMEWORK_CLASSLOAD_FAILED")) return "BLOCKED_CLASSLOAD";
    if (code == 21 && has_exact_marker(output, "FRAMEWORK_JNI_UNAVAILABLE")) return "BLOCKED_JNI";
    if (code == 22 && has_exact_marker(output, "FRAMEWORK_REFLECTION_BLOCKED")) return "BLOCKED_REFLECTION";
    if (code == 23 && has_exact_marker(output, "FRAMEWORK_PROPERTY_SOURCE_MISMATCH")) return "PROPERTY_SOURCE_MISMATCH";
    return base;
}

static const char *clock_verdict(child_result r, const char *output,
                                  const failure_evidence *evidence) {
    const char *markers[] = {"CLOCK_CLASSLOAD_OK", "CLOCK_MONOTONIC_OK", "CLOCK_UNITS_OK",
        "CLOCK_SLEEP_OK", "CLOCK_THREAD_CPU_OK", "HELLO_GUEST_CLOCK_OK", NULL};
    int complete = 1;
    for (int i = 0; markers[i]; i++) complete &= has_exact_marker(output, markers[i]);
    const char *base = smoke_verdict(r, complete, evidence);
    if (strcmp(base, "FAILED") || !r.valid || !WIFEXITED(r.status)) return base;
    int code = WEXITSTATUS(r.status);
    if (code == 30 && has_exact_marker(output, "CLOCK_CLASSLOAD_FAILED")) return "BLOCKED_CLASSLOAD";
    if (code == 31 && has_exact_marker(output, "CLOCK_JNI_UNAVAILABLE")) return "BLOCKED_JNI";
    if (code == 32 && has_exact_marker(output, "CLOCK_ASSERTION_FAILED")) return "FAILED_ASSERTION";
    if (code == 33 && has_exact_marker(output, "CLOCK_REFLECTION_BLOCKED")) return "BLOCKED_REFLECTION";
    if (code == 124 && strstr(evidence->first_error, "GUEST_CLOCK_ERROR")) return "FAILED_NATIVE_CLOCK";
    return base;
}

/* Full native stderr is primary. Logcat is a PID-filtered fallback only. */
static void capture_logcat(pid_t guest_pid, const char *directory,
                           char *report, size_t cap) {
    if (guest_pid <= 0) return;
    char output[PATH_MAX], errors[PATH_MAX], pid_arg[64];
    snprintf(output, sizeof(output), "%s/art_logcat.log", directory);
    snprintf(errors, sizeof(errors), "%s/art_logcat_error.log", directory);
    snprintf(pid_arg, sizeof(pid_arg), "--pid=%d", (int)guest_pid);
    char *const args[] = { "logcat", "-d", "-v", "brief",
                           "-b", "main", "-b", "crash", pid_arg, NULL };
    child_result c = run_child("/system/bin/logcat", args, environ, output, errors, 2500);
    if (!exited_ok(c)) return;
    FILE *f = fopen(output, "r");
    if (!f) return;
    reportf(report, cap, "\n--- logcat（仅本次客体 PID，关键原始行）---\n");
    char line[4096];
    size_t bytes = 0;
    int lines = 0;
    while (fgets(line, sizeof(line), f)) {
        /* Omit stack dump frames, not the initiating failure message. */
        if (strstr(line, "native: #") || strstr(line, "BuildId:") ||
            (strstr(line, "runtime.cc:") && !strstr(line, "Check failed:") &&
             !strstr(line, "Failed to") && !strstr(line, "Runtime aborting")) ||
            strstr(line, "setting boot class path") ||
            strstr(line, "is not in a known location")) continue;
        if (bytes + strlen(line) > 3500 || lines >= 12) break;
        reportf(report, cap, "%s", line);
        bytes += strlen(line);
        lines++;
    }
    fclose(f);
}

static jstring run_guest_test(JNIEnv *env, jobject thiz,
                              jstring rootfsPath, jstring dexPath,
                              jstring nativeLibDir, int profile) {
    (void)thiz;
    const int clock_test = profile == 2;
    const int framework = profile != 0;
    const char *test_name = clock_test ? "CLOCK" : framework ? "FRAMEWORK" : "ART";
    if (!rootfsPath || !dexPath || !nativeLibDir)
        return (*env)->NewStringUTF(env, "ART: 缺少路径参数");
    const char *root = (*env)->GetStringUTFChars(env, rootfsPath, NULL);
    const char *dex = (*env)->GetStringUTFChars(env, dexPath, NULL);
    const char *libdir = (*env)->GetStringUTFChars(env, nativeLibDir, NULL);
    if (!root || !dex || !libdir) {
        if (root) (*env)->ReleaseStringUTFChars(env, rootfsPath, root);
        if (dex) (*env)->ReleaseStringUTFChars(env, dexPath, dex);
        if (libdir) (*env)->ReleaseStringUTFChars(env, nativeLibDir, libdir);
        return NULL;
    }

    char report[REPORT_CAP] = "";
    reportf(report, sizeof(report), "%s_TEST build=20261213-keal-vm-boot-v1\n",
            test_name);
    char linker[PATH_MAX], vm[PATH_MAX], diagnostic[PATH_MAX], cxx[PATH_MAX], bridge[PATH_MAX], clock_bridge[PATH_MAX];
    snprintf(linker, sizeof(linker), "%s/libguestlinker.so", libdir);
    snprintf(vm, sizeof(vm), "%s/libguestdalvikvm.so", libdir);
    snprintf(diagnostic, sizeof(diagnostic), "%s/libguestdiag.so", libdir);
    snprintf(cxx, sizeof(cxx), "%s/libc++.so", libdir);
    snprintf(bridge, sizeof(bridge), "%s/libguestframeworkjni.so", libdir);
    snprintf(clock_bridge, sizeof(clock_bridge), "%s/libguestclockjni.so", libdir);
    reportf(report, sizeof(report), "nativeLibraryDir=%s\n", libdir);
    const char *required[] = { linker, vm, diagnostic, cxx, dex, NULL };
    for (int i = 0; required[i]; i++) {
        struct stat st;
        if (stat(required[i], &st) != 0 || !S_ISREG(st.st_mode) || access(required[i], R_OK) != 0) {
            reportf(report, sizeof(report), "PREFLIGHT FAILED: %s errno=%d\n", required[i], errno);
            goto done;
        }
    }
    if (framework) {
        struct stat st;
        if (stat(bridge, &st) != 0 || !S_ISREG(st.st_mode) || access(bridge, R_OK) != 0) {
            reportf(report, sizeof(report), "PREFLIGHT FAILED: guest property JNI bridge missing: %s\n", bridge);
            goto done;
        }
    }
    if (clock_test && access(clock_bridge, R_OK) != 0) {
        reportf(report, sizeof(report), "PREFLIGHT FAILED: guest clock JNI bridge missing: %s\n", clock_bridge);
        goto done;
    }
    reportf(report, sizeof(report), "installed ELF/libc++: PRESENT\n");

    char libpath[12288] = "", bcp[8192] = "", locations[2048] = "";
    if (add_path(libpath, sizeof(libpath), libdir, "") != 0) goto path_error;
    for (int i = 0; kGuestLibs[i]; i++)
        if (add_path(libpath, sizeof(libpath), root, kGuestLibs[i]) != 0) goto path_error;
    for (int i = 0; kCoreJars[i]; i++) {
        char file[PATH_MAX];
        snprintf(file, sizeof(file), "%s%s", root, kCoreJars[i]);
        if (access(file, R_OK) != 0) {
            reportf(report, sizeof(report), "PREFLIGHT FAILED: core jar missing: %s\n", file);
            goto done;
        }
        if (add_path(bcp, sizeof(bcp), root, kCoreJars[i]) != 0 ||
            add_path(locations, sizeof(locations), "", kCoreJars[i]) != 0) goto path_error;
    }
    if (framework) {
        const char *jar = "/system/framework/framework.jar";
        char file[PATH_MAX];
        snprintf(file, sizeof(file), "%s%s", root, jar);
        if (access(file, R_OK) != 0) {
            reportf(report, sizeof(report), "PREFLIGHT FAILED: guest framework.jar missing: %s\n", file);
            goto done;
        }
        if (add_path(bcp, sizeof(bcp), root, jar) != 0 ||
            add_path(locations, sizeof(locations), "", jar) != 0) goto path_error;
        reportf(report, sizeof(report), "framework bootclasspath extension: guest framework.jar PRESENT\n"
                "JNI bridge: 4 read-only SystemProperties natives, registered after real guest VM creation.\n");
    }
    reportf(report, sizeof(report), "core bootclasspath: 7 JARs PRESENT\nLD_LIBRARY_PATH=%s\n", libpath);

    char logdir[PATH_MAX];
    snprintf(logdir, sizeof(logdir), "%s", dex);
    char *slash = strrchr(logdir, '/');
    if (!slash) goto path_error;
    *slash = 0;
    char out_file[PATH_MAX], err_file[PATH_MAX], list_file[PATH_MAX], list_err[PATH_MAX];
    snprintf(out_file, sizeof(out_file), "%s/art_stdout.log", logdir);
    snprintf(err_file, sizeof(err_file), "%s/art_stderr.log", logdir);
    snprintf(list_file, sizeof(list_file), "%s/art_linker_list.log", logdir);
    snprintf(list_err, sizeof(list_err), "%s/art_linker_list_error.log", logdir);

    char ld_config[PATH_MAX], public_source[PATH_MAX], public_capture[PATH_MAX];
    snprintf(ld_config, sizeof(ld_config), "%s/art_ld.config.txt", logdir);
    if (write_guest_linker_config(ld_config, root, libdir, logdir, libpath) != 0) {
        reportf(report, sizeof(report), "PREFLIGHT FAILED: guest linker config errno=%d (%s)\n",
                errno, strerror(errno));
        goto done;
    }
    snprintf(public_source, sizeof(public_source), "%s/system/etc/public.libraries.txt", root);
    snprintf(public_capture, sizeof(public_capture), "%s/art_public_libraries.log", logdir);
    if (copy_diagnostic_file(public_source, public_capture) != 0) {
        reportf(report, sizeof(report), "PREFLIGHT FAILED: capture guest public-library profile errno=%d\n", errno);
        goto done;
    }
    reportf(report, sizeof(report), "LD_CONFIG_FILE=%s\n"
            "profile=%s; guest-only namespaces; optional NDK libraries nopreload\n",
            ld_config, framework ? "standalone-core+framework.jar" : "standalone-core");

    if (framework) {
        char source[PATH_MAX], target[PATH_MAX];
        snprintf(source, sizeof(source), "%s/system/etc/keal_vm-properties.files", root);
        snprintf(target, sizeof(target), "%s/art_property_manifest.log", logdir);
        if (copy_diagnostic_file(source, target) != 0) {
            reportf(report, sizeof(report), "PREFLIGHT FAILED: guest property manifest unavailable\n");
            goto done;
        }
        snprintf(source, sizeof(source), "%s/system/build.prop", root);
        snprintf(target, sizeof(target), "%s/art_guest_build.prop", logdir);
        if (copy_diagnostic_file(source, target) != 0) {
            reportf(report, sizeof(report), "PREFLIGHT FAILED: guest system/build.prop unavailable\n");
            goto done;
        }
    }
    if (clock_test) {
        char proof[PATH_MAX];
        snprintf(proof, sizeof(proof), "%s/clock_spec_verification.log", logdir);
        if (!has_exact_marker(proof, "CLOCK_SPEC_VERIFIED")) {
            reportf(report, sizeof(report), "PREFLIGHT FAILED: ClockSpecVerifier must bind the actual guest framework.jar before VM launch\n");
            goto done;
        }
        append_log(report, sizeof(report), proof, 1500);
        reportf(report, sizeof(report), "Clock JNI scope: 4 CriticalNative ()J methods; kernel clocks, not constants.\n");
    }
    char preload[PATH_MAX * 3 + 3];
    if (clock_test) snprintf(preload, sizeof(preload), "%s:%s:%s", diagnostic, clock_bridge, bridge);
    else if (framework) snprintf(preload, sizeof(preload), "%s:%s", diagnostic, bridge);
    else snprintf(preload, sizeof(preload), "%s", diagnostic);

    /* Construct envp before fork. Do not mutate/inherit the app's LD_* state. */
    char (*storage)[ENV_VALUE_CAP] = calloc(ENV_CAP, ENV_VALUE_CAP);
    if (!storage) { reportf(report, sizeof(report), "env allocation failed\n"); goto done; }
    char *child_env[ENV_CAP + 1];
    int ec = 0;
#define ADD_ENV(key, value) do { \
    int size = snprintf(storage[ec], ENV_VALUE_CAP, "%s=%s", (key), (value)); \
    if (size < 0 || size >= ENV_VALUE_CAP) { free(storage); goto path_error; } \
    child_env[ec] = storage[ec]; ec++; \
} while (0)
    ADD_ENV("LD_LIBRARY_PATH", libpath);
    ADD_ENV("LD_PRELOAD", preload);
    ADD_ENV("LD_CONFIG_FILE", ld_config);
    ADD_ENV("KEAL_VM_REQUIRE_GUEST_NAMESPACE", "1");
    ADD_ENV("KEAL_VM_GUEST_ROOT", root);
    ADD_ENV("KEAL_VM_NATIVE_LIB_DIR", libdir);
    ADD_ENV("BOOTCLASSPATH", bcp);
    ADD_ENV("PATH", "/system/bin:/system/xbin");
    ADD_ENV("TMPDIR", logdir);
    ADD_ENV("HOME", logdir);
    ADD_ENV("TZ", "UTC");
    ADD_ENV("LANG", "C.UTF-8");
    ADD_ENV("ANDROID_LOG_TAGS", "*:i");
    const char *const roots[][2] = {
        { "ANDROID_ROOT", "/system" },
        { "ANDROID_DATA", "/data" },
        { "ANDROID_ART_ROOT", "/apex/com.android.art" },
        { "ANDROID_RUNTIME_ROOT", "/apex/com.android.runtime" },
        { "ANDROID_I18N_ROOT", "/apex/com.android.i18n" },
        { "ANDROID_TZDATA_ROOT", "/apex/com.android.tzdata" },
        { "ANDROID_CONSCRYPT_ROOT", "/apex/com.android.conscrypt" },
        { "ART_APEX_DATA", "/data/misc/apexdata/com.android.art" }
    };
    for (size_t i = 0; i < sizeof(roots) / sizeof(roots[0]); i++) {
        char value[PATH_MAX];
        snprintf(value, sizeof(value), "%s%s", root, roots[i][1]);
        ADD_ENV(roots[i][0], value);
    }
    child_env[ec] = NULL;
#undef ADD_ENV

    char *const list_args[] = { linker, "--list", vm, NULL };
    child_result l = run_child(linker, list_args, child_env, list_file, list_err, 5000);
    show_status(report, sizeof(report), "linker --list", l);
    reportf(report, sizeof(report), "--- resolved libraries ---\n");
    append_log(report, sizeof(report), list_file, 5000);
    append_log(report, sizeof(report), list_err, 1500);
    if (!exited_ok(l)) {
        reportf(report, sizeof(report), "\n==> LINKER PREFLIGHT FAILED；未尝试启动 ART。\n");
        free(storage);
        goto done;
    }

    char xbc[8300], xlocations[2200], ximage[PATH_MAX + 80];
    snprintf(xbc, sizeof(xbc), "-Xbootclasspath:%s", bcp);
    snprintf(xlocations, sizeof(xlocations), "-Xbootclasspath-locations:%s", locations);
    /* Partial boot-core-libart.art is not a standalone primary boot image.
     * Force an imageless/interpreter baseline; do not run an external dex2oat. */
    snprintf(ximage, sizeof(ximage), "-Ximage:%s/data/keal_vm-no-image.art", root);
    char *const vm_args[] = { linker, vm, xbc, xlocations, ximage,
                             "-Xnoimage-dex2oat", "-Xusejit:false", "-Xint",
                             "-cp", (char *)dex, clock_test ? "ClockProbe" : framework ? "FrameworkProbe" : "HelloGuest",
                             clock_test ? "--bootstrap-clock" : framework ? "--bootstrap-jni" : NULL, NULL };
    child_result r = run_child(linker, vm_args, child_env, out_file, err_file, 30000);
    free(storage);
    show_status(report, sizeof(report), test_name, r);
    reportf(report, sizeof(report), "--- stdout ---\n");
    append_log(report, sizeof(report), out_file, framework ? 4000 : 2000);
    reportf(report, sizeof(report), "--- stderr（原始开头，根因优先）---\n");
    append_log(report, sizeof(report), err_file, 7000);
    if (!exited_ok(r)) capture_logcat(r.pid, logdir, report, sizeof(report));
    failure_evidence evidence = {0};
    scan_failure_file(err_file, &evidence);
    if (!exited_ok(r)) {
        char logcat_file[PATH_MAX];
        snprintf(logcat_file, sizeof(logcat_file), "%s/art_logcat.log", logdir);
        scan_failure_file(logcat_file, &evidence);
    }
    const char *verdict = clock_test ? clock_verdict(r, out_file, &evidence)
            : framework ? framework_verdict(r, out_file, &evidence)
            : smoke_verdict(r, has_success_marker(out_file), &evidence);
    reportf(report, sizeof(report), "\n完整日志目录: %s\n", logdir);
    reportf(report, sizeof(report), "==> %s_SMOKE_TEST %s\n", test_name, verdict);
    if (clock_test) {
        reportf(report, sizeof(report), "时钟范围：4个CriticalNative真实内核时钟读取；不含消息循环或系统服务。\n");
        reportf(report, sizeof(report), "CLOCK_MONOTONIC/BOOTTIME/线程CPU、单位和休眠增量按独立标志验收。\n");
    } else if (framework) {
        reportf(report, sizeof(report), "framework 类加载: %s\n",
                has_exact_marker(out_file, "FRAMEWORK_CLASSLOAD_OK") ? "PASSED" : "NOT VERIFIED");
        reportf(report, sizeof(report), "SystemProperties JNI 调用: %s\n",
                has_exact_marker(out_file, "FRAMEWORK_SYSTEM_PROPERTIES_JNI_OK") ? "RETURNED (需同时核对客体SDK)" : "NOT VERIFIED");
        reportf(report, sizeof(report), "JNI覆盖范围：4个只读属性key接口；不含属性写入、服务及完整AndroidRuntime。\n");
    }
    if (!strcmp(verdict, "PASSED"))
        reportf(report, sizeof(report), "已验证退出码0 + %s\n",
                clock_test ? "HELLO_GUEST_CLOCK_OK (真实时钟、单位、休眠与CPU检查)"
                : framework ? "HELLO_GUEST_FRAMEWORK_OK (属性与Build SDK均为35)" : "HELLO_GUEST_ART_OK");
    else {
        if (evidence.first_error[0])
            reportf(report, sizeof(report), "首个关键错误: %s\n", evidence.first_error);
        else if (strcmp(verdict, "BLOCKED_JNI") && strcmp(verdict, "BLOCKED_CLASSLOAD") &&
                 strcmp(verdict, "BLOCKED_REFLECTION") && strcmp(verdict, "PROPERTY_SOURCE_MISMATCH"))
            reportf(report, sizeof(report), "首个根因尚未定位；请导出完整日志，不能仅凭堆栈尾部判断。\n");
        if (!strcmp(verdict, "BLOCKED_JNI"))
            reportf(report, sizeof(report), "%s native 方法尚未注册；类加载成功不等于JNI可用。\n", test_name);
        if (!strcmp(verdict, "BLOCKED_REFLECTION"))
            reportf(report, sizeof(report), "framework 反射调用不可用，详见原始Java异常。\n");
        if (!strcmp(verdict, "BLOCKED_CLASSLOAD"))
            reportf(report, sizeof(report), "framework 类或其依赖尚未成功加载。\n");
        if (!strcmp(verdict, "PROPERTY_SOURCE_MISMATCH"))
            reportf(report, sizeof(report), "JNI返回的属性不是固定客体SDK35；拒绝将宿主属性当作客体成功。\n");
        if (!strcmp(verdict, "FAILED_FATAL"))
            reportf(report, sizeof(report), "已记录致命错误/崩溃证据；不将其归为普通启动超时。\n");
        if (r.timed_out)
            reportf(report, sizeof(report), "另外：等待退出达到30秒；supervisor_SIGKILL_sent=%s。"
                    "这不代表最初崩溃信号是SIGKILL。\n", r.timeout_kill_sent ? "yes" : "no");
        reportf(report, sizeof(report), "%s\n", clock_test
                ? "未验证 SystemClock 测试通过；核心和属性测试保持独立。"
                : framework ? "未验证 framework/JNI 测试通过；核心ART测试保持独立。"
                : "未验证 HelloGuest 成功执行。");
    }
    goto done;

path_error:
    reportf(report, sizeof(report), "PREFLIGHT FAILED: 路径或环境变量超出缓冲区\n");
done:
    (*env)->ReleaseStringUTFChars(env, rootfsPath, root);
    (*env)->ReleaseStringUTFChars(env, dexPath, dex);
    (*env)->ReleaseStringUTFChars(env, nativeLibDir, libdir);
    return (*env)->NewStringUTF(env, report);
}

JNIEXPORT jstring JNICALL
Java_keal_vm_GuestRuntime_nativeArtTest(JNIEnv *env, jobject thiz,
        jstring rootfsPath, jstring dexPath, jstring nativeLibDir) {
    return run_guest_test(env, thiz, rootfsPath, dexPath, nativeLibDir, 0);
}

JNIEXPORT jstring JNICALL
Java_keal_vm_GuestRuntime_nativeFrameworkTest(JNIEnv *env, jobject thiz,
        jstring rootfsPath, jstring dexPath, jstring nativeLibDir) {
    return run_guest_test(env, thiz, rootfsPath, dexPath, nativeLibDir, 1);
}

JNIEXPORT jstring JNICALL
Java_keal_vm_GuestRuntime_nativeClockTest(JNIEnv *env, jobject thiz,
        jstring rootfsPath, jstring dexPath, jstring nativeLibDir) {
    return run_guest_test(env, thiz, rootfsPath, dexPath, nativeLibDir, 2);
}
