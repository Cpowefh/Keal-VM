/* Original Keal-VM guest diagnostics. Loaded only after exec, not by the
 * host app. The guest linker's own namespace checks remain in force. */
#define _GNU_SOURCE 1
#include <android/log.h>
#include <dlfcn.h>
#include <link.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdint.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>

static int required;
static const char *guest_root;
static const char *native_dir;
static char guest_real[PATH_MAX];
static char native_real[PATH_MAX];

void __android_log_logd_logger(const struct __android_log_message *message) {
    __android_log_stderr_logger(message);
}

static int under(const char *path, const char *directory) {
    if (!directory || !directory[0]) return 0;
    size_t n = strlen(directory);
    return !strncmp(path, directory, n) && (path[n] == '/' || path[n] == 0);
}

/* Bionic gives its own linker a synthetic /system/bin/linker64 label even
 * when this exact ELF was exec-ed from nativeLibraryDir. Accept that label
 * only after the actual mapping's device+inode matches our installed ELF. */
static int installed_linker_mapping(const struct dl_phdr_info *info, char *provider, size_t cap) {
    char expected[PATH_MAX];
    snprintf(expected, sizeof(expected), "%s/libguestlinker.so", native_dir);
    struct stat st;
    if (stat(expected, &st) != 0) return 0;
    uintptr_t address = info->dlpi_addr;
    for (int i = 0; i < info->dlpi_phnum; ++i) {
        if (info->dlpi_phdr[i].p_type == PT_LOAD && info->dlpi_phdr[i].p_memsz) {
            address += info->dlpi_phdr[i].p_vaddr;
            break;
        }
    }
    FILE *maps = fopen("/proc/self/maps", "r");
    if (!maps) return 0;
    char line[PATH_MAX + 256];
    int found = 0;
    while (fgets(line, sizeof(line), maps)) {
        unsigned long start, end, inode;
        unsigned int device_major, device_minor;
        int used = 0;
        if (sscanf(line, "%lx-%lx %*s %*s %x:%x %lu %n", &start, &end,
                   &device_major, &device_minor, &inode, &used) != 5) continue;
        if (address < start || address >= end) continue;
        if (inode == (unsigned long)st.st_ino && device_major == major(st.st_dev) &&
            device_minor == minor(st.st_dev)) {
            const char *path = line + used;
            while (*path == ' ') path++;
            snprintf(provider, cap, "%s", path);
            provider[strcspn(provider, "\r\n")] = 0;
            found = 1;
        }
        break;
    }
    fclose(maps);
    return found;
}

struct map_check { const char *phase; int detail; int count; int outside; };
static int check_object(struct dl_phdr_info *info, size_t size, void *opaque) {
    (void)size;
    struct map_check *state = opaque;
    const char *path = info->dlpi_name;
    if (!path || !path[0] || !strcmp(path, "linux-vdso.so.1") || !strcmp(path, "[vdso]"))
        return 0;
    state->count++;
    if (state->detail) fprintf(stderr, "GUEST_MAP phase=%s path=%s\n", state->phase, path);
    if (!under(path, guest_root) && !under(path, guest_real) &&
        !under(path, native_dir) && !under(path, native_real)) {
        char provider[PATH_MAX];
        if ((!strcmp(path, "/system/bin/linker64") ||
             !strcmp(path, "/apex/com.android.runtime/bin/linker64")) &&
            installed_linker_mapping(info, provider, sizeof(provider))) {
            fprintf(stderr, "GUEST_LINKER_BACKING phase=%s verified_device_inode=yes path=%s\n",
                    state->phase, provider);
            return 0;
        }
        state->outside++;
        fprintf(stderr, "GUEST_DIAG_FATAL outside_guest_library=%s\n", path);
    }
    return 0;
}

static void verify_objects(const char *phase, int detail) {
    if (!required) return;
    struct map_check state = { .phase = phase, .detail = detail };
    dl_iterate_phdr(check_object, &state);
    fprintf(stderr, "GUEST_PROVENANCE phase=%s objects=%d outside=%d\n",
            phase, state.count, state.outside);
    fflush(stderr);
    if (state.outside) _exit(126);
}

static void final_objects(void) { verify_objects("exit", 1); }

__attribute__((constructor)) static void guest_diagnostics_init(void) {
    __android_log_set_logger(__android_log_stderr_logger);
    __android_log_set_minimum_priority(ANDROID_LOG_INFO);
    Dl_info info = {0};
    void *symbol = dlsym(RTLD_DEFAULT, "_ZNSt3__122__libcpp_verbose_abortEPKcz");
    const char *library = "MISSING";
    if (symbol && dladdr(symbol, &info) && info.dli_fname) library = info.dli_fname;
    fprintf(stderr, "GUEST_DIAG pid=%d libcxx_symbol=%s\n", (int)getpid(), library);

    const char *flag = getenv("KEAL_VM_REQUIRE_GUEST_NAMESPACE");
    required = flag && !strcmp(flag, "1");
    if (!required) { fflush(stderr); return; }
    guest_root = getenv("KEAL_VM_GUEST_ROOT");
    native_dir = getenv("KEAL_VM_NATIVE_LIB_DIR");
    if (!guest_root || !native_dir || !realpath(guest_root, guest_real) ||
        !realpath(native_dir, native_real)) {
        fprintf(stderr, "GUEST_DIAG_FATAL guest provenance roots unavailable\n");
        fflush(stderr);
        _exit(125);
    }

    /* libdl_android is the original guest library. This is its supported
     * private-platform namespace query, not a replacement loader or symbol stub. */
    void *handle = dlopen("libdl_android.so", RTLD_NOW | RTLD_LOCAL);
    void *(*get_namespace)(const char *) = handle ?
            (void *(*)(const char *))dlsym(handle, "android_get_exported_namespace") : NULL;
    void *guest = get_namespace ? get_namespace("keal_vm_guest") : NULL;
    void *system = get_namespace ? get_namespace("system") : NULL;
    void *art = get_namespace ? get_namespace("com_android_art") : NULL;
    const char *config = getenv("LD_CONFIG_FILE");
    fprintf(stderr, "GUEST_NAMESPACE config=%s guest=%s system=%s art=%s\n",
            config ? config : "MISSING", guest ? "present" : "MISSING",
            system ? "present" : "MISSING", art ? "present" : "MISSING");
    if (!guest || !system || !art) {
        fprintf(stderr, "GUEST_DIAG_FATAL private guest linker config inactive; refusing host namespace fallback\n");
        fflush(stderr);
        _exit(125);
    }
    verify_objects("start", 0);
    if (atexit(final_objects) != 0) {
        fprintf(stderr, "GUEST_DIAG_FATAL unable to register provenance check\n");
        fflush(stderr);
        _exit(125);
    }
    fflush(stderr);
}
