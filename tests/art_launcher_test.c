/* Host-side regression tests for subprocess statuses and success detection.
 * Compile using a host JDK's jni.h; no Android device or project reference code.
 */
#include "../host-app/src/main/cpp/vm_art.c"
#include <assert.h>
#include <sys/resource.h>

int main(int argc, char **argv) {
    assert(argc == 2);
    struct rlimit no_core = {0, 0};
    setrlimit(RLIMIT_CORE, &no_core);
    char output[PATH_MAX], errors[PATH_MAX];
    snprintf(output, sizeof(output), "%s/launcher-test.stdout", argv[1]);
    snprintf(errors, sizeof(errors), "%s/launcher-test.stderr", argv[1]);

    char *const ok[] = { "sh", "-c", "echo HELLO_GUEST_ART_OK", NULL };
    child_result r = run_child("/bin/sh", ok, environ, output, errors, 1000);
    assert(exited_ok(r));
    assert(has_success_marker(output));

    char *const bad[] = { "sh", "-c", "exit 7", NULL };
    r = run_child("/bin/sh", bad, environ, output, errors, 1000);
    assert(r.valid && !r.timed_out && !exited_ok(r));
    assert(WIFEXITED(r.status) && WEXITSTATUS(r.status) == 7);
    assert(!has_success_marker(output));

    char *const term[] = { "sh", "-c", "kill -TERM $$", NULL };
    r = run_child("/bin/sh", term, environ, output, errors, 1000);
    assert(r.valid && !r.timed_out && WIFSIGNALED(r.status));
    assert(WTERMSIG(r.status) == SIGTERM);

    char *const slow[] = { "sleep", "2", NULL };
    r = run_child("/bin/sleep", slow, environ, output, errors, 100);
    assert(r.valid && r.timed_out && !exited_ok(r));
    assert(WIFSIGNALED(r.status) && WTERMSIG(r.status) == SIGKILL);

    char *const missing[] = { "missing", NULL };
    r = run_child("/no/such/keal_vm-executable", missing, environ, output, errors, 1000);
    assert(r.valid && WIFEXITED(r.status) && WEXITSTATUS(r.status) == 127);

    char *const false_marker[] = { "sh", "-c", "echo NOT_HELLO_GUEST_ART_OK", NULL };
    r = run_child("/bin/sh", false_marker, environ, output, errors, 1000);
    assert(exited_ok(r) && !has_success_marker(output));
    failure_evidence evidence = {0};
    assert(!strcmp(smoke_verdict(r, 1, &evidence), "PASSED"));

    char *const external_kill[] = { "sh", "-c", "kill -KILL $$", NULL };
    r = run_child("/bin/sh", external_kill, environ, output, errors, 1000);
    assert(r.valid && !r.timed_out && WIFSIGNALED(r.status));
    assert(WTERMSIG(r.status) == SIGKILL);
    assert(!strcmp(smoke_verdict(r, 0, &evidence), "FAILED"));

    char *const crash_then_stall[] = { "sh", "-c",
        "printf 'Failed to get system namespace for loading libandroid.so\\n' >&2; "
        "printf 'F/nativebridge: fatal error\\nRuntime aborting...\\n' >&2; "
        "exec sleep 2", NULL };
    r = run_child("/bin/sh", crash_then_stall, environ, output, errors, 150);
    assert(r.valid && r.timed_out && r.timeout_kill_sent);
    scan_failure_file(errors, &evidence);
    assert(evidence.fatal);
    assert(strstr(evidence.first_error, "Failed to get system namespace"));
    assert(!strcmp(smoke_verdict(r, 0, &evidence), "FAILED_FATAL"));

    char *const genuine_stall[] = { "sleep", "2", NULL };
    r = run_child("/bin/sleep", genuine_stall, environ, output, errors, 100);
    evidence = (failure_evidence){0};
    scan_failure_file(errors, &evidence);
    assert(!evidence.fatal);
    assert(!strcmp(smoke_verdict(r, 0, &evidence), "TIMEOUT"));

    char *const logcat_crash[] = { "sh", "-c",
        "printf 'F/libc (123): Fatal signal 6 (SIGABRT) in tid 123\\n' >&2", NULL };
    r = run_child("/bin/sh", logcat_crash, environ, output, errors, 1000);
    evidence = (failure_evidence){0};
    scan_failure_file(errors, &evidence);
    assert(evidence.fatal && strstr(evidence.first_error, "SIGABRT"));
    assert(!strcmp(smoke_verdict(r, 1, &evidence), "FAILED_FATAL"));

    char *const stack_only[] = { "sh", "-c",
        "printf 'Runtime aborting...\\nF/art: main prio=5\\n"
        "F/art: native: #00 fake_frame\\n' >&2", NULL };
    r = run_child("/bin/sh", stack_only, environ, output, errors, 1000);
    evidence = (failure_evidence){0};
    scan_failure_file(errors, &evidence);
    assert(evidence.fatal && !evidence.first_error[0]);

    char config[PATH_MAX];
    snprintf(config, sizeof(config), "%s/unit-ld.config.txt", argv[1]);
    assert(write_guest_linker_config(config, argv[1], argv[1], argv[1], argv[1]) == 0);
    char config_text[24576] = "";
    append_log(config_text, sizeof(config_text), config, 22000);
    assert(strstr(config_text, "namespace.default.isolated = true"));
    assert(strstr(config_text, "namespace.keal_vm_guest.visible = true"));
    assert(strstr(config_text, "namespace.system.link.default.allow_all_shared_libs = true"));
    assert(!strstr(config_text, "dir.keal_vm = /\n"));
    assert(!strstr(config_text, "/system/lib64"));
    assert(write_guest_linker_config(config, "/bad\npath", argv[1], argv[1], argv[1]) == -1);
    assert(errno == EINVAL);

    char *const blocked_jni[] = { "sh", "-c", "echo FRAMEWORK_JNI_UNAVAILABLE; exit 21", NULL };
    r = run_child("/bin/sh", blocked_jni, environ, output, errors, 1000);
    evidence = (failure_evidence){0};
    assert(!strcmp(framework_verdict(r, output, &evidence), "BLOCKED_JNI"));
    evidence.fatal = 1;
    assert(!strcmp(framework_verdict(r, output, &evidence), "FAILED_FATAL"));
    evidence.fatal = 0;
    char *const class_only[] = { "sh", "-c", "echo FRAMEWORK_CLASSLOAD_OK", NULL };
    r = run_child("/bin/sh", class_only, environ, output, errors, 1000);
    assert(!strcmp(framework_verdict(r, output, &evidence), "FAILED"));
    char *const wrong_marker[] = { "sh", "-c", "echo HELLO_GUEST_ART_OK", NULL };
    r = run_child("/bin/sh", wrong_marker, environ, output, errors, 1000);
    assert(!strcmp(framework_verdict(r, output, &evidence), "FAILED"));
    char *const framework_ok[] = { "sh", "-c", "printf 'FRAMEWORK_SYSTEM_PROPERTIES_JNI_OK\\nFRAMEWORK_PROPERTY_TYPES_OK\\nFRAMEWORK_BUILD_SDK=35\\nHELLO_GUEST_FRAMEWORK_OK\\n'", NULL };
    r = run_child("/bin/sh", framework_ok, environ, output, errors, 1000);
    assert(!strcmp(framework_verdict(r, output, &evidence), "PASSED"));
    assert(!has_success_marker(output));
    char *const host_property[] = { "sh", "-c", "echo FRAMEWORK_PROPERTY_SOURCE_MISMATCH; exit 23", NULL };
    r = run_child("/bin/sh", host_property, environ, output, errors, 1000);
    assert(!strcmp(framework_verdict(r, output, &evidence), "PROPERTY_SOURCE_MISMATCH"));
    FILE *marker_file = fopen(output, "w");
    assert(marker_file);
    for (int i = 0; i < 1023; i++) fputc('x', marker_file);
    fputs("HELLO_GUEST_ART_OK\n", marker_file);
    fclose(marker_file);
    assert(!has_success_marker(output));

    char *const clock_ok[] = { "sh", "-c", "printf 'CLOCK_CLASSLOAD_OK\\nCLOCK_MONOTONIC_OK\\nCLOCK_UNITS_OK\\nCLOCK_SLEEP_OK\\nCLOCK_THREAD_CPU_OK\\nHELLO_GUEST_CLOCK_OK\\n'", NULL };
    evidence = (failure_evidence){0};
    r = run_child("/bin/sh", clock_ok, environ, output, errors, 1000);
    assert(!strcmp(clock_verdict(r, output, &evidence), "PASSED"));
    assert(!has_success_marker(output));
    assert(strcmp(framework_verdict(r, output, &evidence), "PASSED"));
    evidence.fatal = 1;
    assert(!strcmp(clock_verdict(r, output, &evidence), "FAILED_FATAL"));
    evidence.fatal = 0;
    char *const clock_incomplete[] = { "sh", "-c", "echo HELLO_GUEST_CLOCK_OK", NULL };
    r = run_child("/bin/sh", clock_incomplete, environ, output, errors, 1000);
    assert(!strcmp(clock_verdict(r, output, &evidence), "FAILED"));
    char *const clock_missing[] = { "sh", "-c", "echo CLOCK_JNI_UNAVAILABLE; exit 31", NULL };
    r = run_child("/bin/sh", clock_missing, environ, output, errors, 1000);
    assert(!strcmp(clock_verdict(r, output, &evidence), "BLOCKED_JNI"));
    char *const clock_native_error[] = { "sh", "-c", "echo GUEST_CLOCK_ERROR kernel_failure >&2; exit 124", NULL };
    r = run_child("/bin/sh", clock_native_error, environ, output, errors, 1000);
    scan_failure_file(errors, &evidence);
    assert(!r.timed_out && !strcmp(clock_verdict(r, output, &evidence), "FAILED_NATIVE_CLOCK"));
    evidence = (failure_evidence){0};
    char *const clock_bad_measurement[] = { "sh", "-c", "echo CLOCK_ASSERTION_FAILED; exit 32", NULL };
    r = run_child("/bin/sh", clock_bad_measurement, environ, output, errors, 1000);
    assert(!strcmp(clock_verdict(r, output, &evidence), "FAILED_ASSERTION"));

    puts("PASS: exit 0, exit 7, signal, genuine timeout, exec failure, exact marker; "
         "external SIGKILL is not timeout; fatal-before-deadline and logcat SIGABRT "
         "are FAILED_FATAL; stack-only does not invent a root cause; private config writer; separate framework markers and BLOCKED_JNI; host-SDK mismatch; overlong-line marker rejection; independent clock markers, semantic failures and native exit124 is not a timeout");
    return 0;
}
