/*
 * 环境探测：完整 Android 启动前必须搞清楚的能力边界。
 * 结果直接打到 logcat（tag: Keal-VMProbe）。
 */
#include <jni.h>
#include <android/log.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/utsname.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <dirent.h>

#define TAG "Keal-VMProbe"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)

static void probe_binder(void) {
    const char *paths[] = {
        "/dev/binder", "/dev/hwbinder", "/dev/vndbinder",
        "/dev/binderfs/binder", NULL
    };
    for (int i = 0; paths[i]; i++) {
        struct stat st;
        int r = stat(paths[i], &st);
        LOGI("stat(%s) = %d errno=%d(%s) mode=0%o", paths[i], r,
             r ? errno : 0, r ? strerror(errno) : "ok",
             r ? 0 : (unsigned)st.st_mode);
        int fd = open(paths[i], O_RDWR | O_CLOEXEC);
        LOGI("  open(O_RDWR) = %d errno=%d(%s)", fd, fd < 0 ? errno : 0,
             fd < 0 ? strerror(errno) : "ok");
        if (fd >= 0) {
            /* 试着发起 binder 版本查询 ioctl (BINDER_VERSION = _IOWR('b',9,struct binder_version)) */
            struct { int protocol_version; } ver = { 0 };
            long rc = syscall(SYS_ioctl, fd, 0xc0046209 /*BINDER_VERSION*/, &ver);
            LOGI("  BINDER_VERSION ioctl = %ld errno=%d proto=%d", rc,
                 rc < 0 ? errno : 0, ver.protocol_version);
            close(fd);
        }
    }
}

static void probe_selinux(void) {
    char buf[256] = {0};
    int fd = open("/proc/self/attr/current", O_RDONLY);
    if (fd >= 0) {
        int n = read(fd, buf, sizeof(buf) - 1);
        if (n > 0) { buf[n] = 0; LOGI("selinux context: %s", buf); }
        close(fd);
    } else {
        LOGI("selinux: cannot read attr/current errno=%d", errno);
    }
    fd = open("/sys/fs/selinux/enforce", O_RDONLY);
    LOGI("selinux enforce readable=%d errno=%d", fd >= 0, fd < 0 ? errno : 0);
    if (fd >= 0) close(fd);
}

static void probe_caps(void) {
    FILE *f = fopen("/proc/self/status", "r");
    if (!f) return;
    char line[512];
    while (fgets(line, sizeof(line), f)) {
        if (!strncmp(line, "Cap", 3) || !strncmp(line, "Seccomp", 7) ||
            !strncmp(line, "NoNewPrivs", 10) || !strncmp(line, "Uid", 3)) {
            LOGI("%s", line);
        }
    }
    fclose(f);
}

static void probe_mount(void) {
    FILE *f = fopen("/proc/mounts", "r");
    if (!f) return;
    char line[1024];
    int n = 0;
    while (fgets(line, sizeof(line), f) && n < 40) {
        if (strstr(line, " / ") || strstr(line, "/dev ") ||
            strstr(line, "/apex") || strstr(line, "/system")) {
            LOGI("mount: %s", line);
            n++;
        }
    }
    fclose(f);
}

static void probe_devices(void) {
    const char *devs[] = {
        "/dev/ashmem", "/dev/ion", "/dev/kgsl-3d0", "/dev/mali0",
        "/dev/dri/renderD128", "/dev/input/event0", "/dev/null",
        "/dev/zero", "/dev/urandom", "/dev/__properties__", NULL
    };
    for (int i = 0; devs[i]; i++) {
        struct stat st;
        int r = stat(devs[i], &st);
        LOGI("dev %-24s exists=%d errno=%d", devs[i], r == 0, r ? errno : 0);
    }
}

static void probe_proc_fs(void) {
    /* 能否挂载 / 能否创建 namespace */
    long rc = syscall(SYS_unshare, 0x00020000 /*CLONE_NEWNS*/);
    LOGI("unshare(CLONE_NEWNS) = %ld errno=%d(%s)", rc, rc < 0 ? errno : 0,
         rc < 0 ? strerror(errno) : "ok");
}

static void probe_uid(void) {
    LOGI("uid=%d euid=%d gid=%d", getuid(), geteuid(), getgid());
    struct utsname u;
    if (uname(&u) == 0) LOGI("kernel: %s %s %s", u.sysname, u.release, u.machine);
}

JNIEXPORT jstring JNICALL
Java_keal_vm_GuestRuntime_nativeProbeEnv(JNIEnv *env, jobject thiz) {
    LOGI("===== Keal-VM 环境探测开始 =====");
    probe_uid();
    probe_caps();
    probe_selinux();
    probe_binder();
    probe_devices();
    probe_mount();
    probe_proc_fs();
    LOGI("===== 探测结束（详见 logcat -s Keal-VMProbe）=====");

    char *out = NULL;
    size_t len = 0;
    FILE *m = open_memstream(&out, &len);
    if (m) {
        fprintf(m, "uid=%d euid=%d\n", getuid(), geteuid());
        fprintf(m, "binder: ");
        int fd = open("/dev/binder", O_RDWR | O_CLOEXEC);
        if (fd >= 0) {
            fprintf(m, "OPEN OK (fd=%d)\n", fd);
            close(fd);
        } else {
            int e = errno;
            fprintf(m, "DENIED errno=%d(%s)\n", e, strerror(e));
        }
        fd = open("/dev/hwbinder", O_RDWR | O_CLOEXEC);
        if (fd >= 0) { fprintf(m, "hwbinder: OPEN OK\n"); close(fd); }
        else { int e = errno; fprintf(m, "hwbinder: DENIED errno=%d(%s)\n", e, strerror(e)); }

        /* binderfs：能否创建独立 binder context（决定 servicemanager 能否隔离） */
        struct stat bst;
        int be = stat("/dev/binderfs", &bst);
        fprintf(m, "binderfs dir: %s (errno=%d)\n", be == 0 ? "EXISTS" : "MISSING",
                be ? errno : 0);
        if (be == 0) {
            int tfd = open("/dev/binderfs", O_RDONLY | O_DIRECTORY);
            fprintf(m, "binderfs open: %s\n", tfd >= 0 ? "OK" : strerror(errno));
            if (tfd >= 0) close(tfd);
            /* 尝试 mkdir（可能失败，但探测一下） */
            int mk = mkdir("/dev/binderfs/keal_vm_probe", 0666);
            fprintf(m, "binderfs mkdir: %s (errno=%d)\n",
                    mk == 0 ? "OK" : strerror(errno), mk ? errno : 0);
            if (mk == 0) rmdir("/dev/binderfs/keal_vm_probe");
        }

        /* 决定性验证：能否成为 binder context manager（客体 servicemanager 必需） */
        fd = open("/dev/binder", O_RDWR | O_CLOEXEC);
        if (fd >= 0) {
            long cm = syscall(SYS_ioctl, fd, 0x40046207 /*BINDER_SET_CONTEXT_MGR*/, 0);
            int e = errno;
            fprintf(m, "BINDER_SET_CONTEXT_MGR: %s (errno=%d %s)\n",
                    cm == 0 ? "OK (宿主 servicemanager 未占用?)"
                            : "DENIED (宿主已占用/无权限)",
                    cm < 0 ? e : 0, cm < 0 ? strerror(e) : "ok");
            close(fd);
        }

        /* capabilities（能否 mount / 创建 namespace） */
        fprintf(m, "--- CapEff ---\n");
        FILE *stf = fopen("/proc/self/status", "r");
        if (stf) {
            char ln[512];
            while (fgets(ln, sizeof(ln), stf)) {
                if (!strncmp(ln, "CapEff:", 7) || !strncmp(ln, "Seccomp:", 8) ||
                    !strncmp(ln, "NoNewPrivs:", 11)) {
                    fputs(ln, m);
                }
            }
            fclose(stf);
        }

        /* unshare namespace 能力 */
        long ur = syscall(SYS_unshare, 0x00020000 /*CLONE_NEWNS*/);
        fprintf(m, "unshare(NEWNS): %s (errno=%d)\n",
                ur == 0 ? "OK" : "DENIED", ur < 0 ? errno : 0);
        fclose(m);
    }
    jstring ret = (*env)->NewStringUTF(env, out ? out : "probe failed");
    free(out);
    return ret;
}
