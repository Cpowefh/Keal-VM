/*
 * Keal-VM - 从 gzip tar 解包到 App 私有目录
 *
 * 实现策略：一次性把 gzip 解压到内存（tiny rootfs 解压后约 11MB），
 * 再用标准 tar 解析。避免流式 inflate 的状态管理复杂性。
 * 输入是普通文件路径（Java 层已把 asset 复制到 cache）。
 */
#include <jni.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <errno.h>
#include <zlib.h>

#define TAR_BLOCK 512

static int ensure_dir(const char *path) {
    struct stat st;
    if (stat(path, &st) == 0 && S_ISDIR(st.st_mode)) return 0;
    if (mkdir(path, 0755) != 0 && errno != EEXIST) return -1;
    return 0;
}

static int ensure_parents(const char *path) {
    char buf[4096];
    snprintf(buf, sizeof(buf), "%s", path);
    char *p = buf;
    while ((p = strchr(p + 1, '/')) != NULL) {
        char old = *p; *p = 0;
        ensure_dir(buf);
        *p = old; p++;
    }
    return 0;
}

static long tar_octal(const char *s, size_t len) {
    long v = 0;
    for (size_t i = 0; i < len; i++) {
        if (s[i] >= '0' && s[i] <= '7') v = v * 8 + (s[i] - '0');
        else if (s[i] == 0 || s[i] == ' ') continue;
        else break;
    }
    return v;
}

/* 读取整个文件到内存 */
static unsigned char *read_file(const char *path, size_t *out_len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0) { fclose(f); return NULL; }
    unsigned char *buf = malloc((size_t)sz);
    if (!buf) { fclose(f); return NULL; }
    size_t rd = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    if (rd != (size_t)sz) { free(buf); return NULL; }
    *out_len = rd;
    return buf;
}

/* gzip 解压到内存。成功返回 buffer（调用方 free），失败 NULL。 */
static unsigned char *gunzip_all(const unsigned char *in, size_t in_len,
                                 size_t *out_len) {
    z_stream zs;
    memset(&zs, 0, sizeof(zs));
    if (inflateInit2(&zs, 15 + 16) != Z_OK) return NULL;

    size_t cap = in_len * 4 + 65536;
    unsigned char *out = malloc(cap);
    if (!out) { inflateEnd(&zs); return NULL; }

    zs.next_in = (Bytef *)in;
    zs.avail_in = (uInt)in_len;
    size_t total = 0;

    for (;;) {
        if (total >= cap) {
            cap *= 2;
            unsigned char *nb = realloc(out, cap);
            if (!nb) { free(out); inflateEnd(&zs); return NULL; }
            out = nb;
        }
        zs.next_out = out + total;
        zs.avail_out = (uInt)(cap - total);
        int zr = inflate(&zs, Z_NO_FLUSH);
        total = cap - zs.avail_out;
        if (zr == Z_STREAM_END) break;
        if (zr != Z_OK) { free(out); inflateEnd(&zs); return NULL; }
        if (zs.avail_in == 0 && zs.avail_out != 0) break;
    }
    inflateEnd(&zs);
    *out_len = total;
    return out;
}

/* 解析 tar 并写文件。返回写入的文件数，<0 表示错误。 */
static int extract_tar(const unsigned char *tar, size_t tar_len, const char *dest) {
    size_t off = 0;
    int files = 0;
    char outpath[4096];

    while (off + TAR_BLOCK <= tar_len) {
        const unsigned char *hdr = tar + off;
        /* 全零块 = 结束 */
        int all_zero = 1;
        for (int i = 0; i < TAR_BLOCK; i++) {
            if (hdr[i] != 0) { all_zero = 0; break; }
        }
        if (all_zero) break;

        char name[257] = {0};
        memcpy(name, hdr, 100);
        long mode = tar_octal((const char *)hdr + 100, 8);  /* 权限位 */
        long size = tar_octal((const char *)hdr + 124, 12);
        char type = (char)hdr[156];
        /* ustar 前缀 */
        char prefix[156] = {0};
        memcpy(prefix, hdr + 345, 155);
        char fullname[512] = {0};
        if (prefix[0]) snprintf(fullname, sizeof(fullname), "%s/%s", prefix, name);
        else snprintf(fullname, sizeof(fullname), "%s", name);

        off += TAR_BLOCK;

        /* 去掉 "./" 和开头 "/" */
        const char *rel = fullname;
        while (rel[0] == '.') rel++;
        while (rel[0] == '/') rel++;

        if (rel[0] && size >= 0) {
            snprintf(outpath, sizeof(outpath), "%s/%s", dest, rel);
            ensure_parents(outpath);

            int is_dir = (type == '5') ||
                         (rel[0] && rel[strlen(rel) - 1] == '/');
            if (is_dir) {
                ensure_dir(outpath);
            } else if (type == '2') {
                /* 符号链接：tar 的 linkname 在偏移 157，长度 100 */
                char linkname[257] = {0};
                memcpy(linkname, hdr + 157, 100);
                unlink(outpath);
                symlink(linkname, outpath);
                files++;
            } else if (type == '0' || type == 0 || type == '\0') {
                if (off + (size_t)size <= tar_len) {
                    FILE *f = fopen(outpath, "wb");
                    if (f) {
                        fwrite(tar + off, 1, (size_t)size, f);
                        fclose(f);
                        /* 恢复执行权限（客体 linker/ELF 必需） */
                        if (mode > 0) chmod(outpath, (mode_t)(mode & 07777));
                        files++;
                    }
                }
            }
        }

        /* 跳到下一个块边界 */
        size_t data = (size_t)(size > 0 ? size : 0);
        off += data;
        size_t pad = (TAR_BLOCK - (data % TAR_BLOCK)) % TAR_BLOCK;
        off += pad;
    }
    return files;
}

JNIEXPORT jint JNICALL
Java_keal_vm_GuestRuntime_nativeUnpackRootfs(JNIEnv *env, jobject thiz,
                                                        jstring tarPath, jstring dest) {
    const char *tp = (*env)->GetStringUTFChars(env, tarPath, NULL);
    const char *dp = (*env)->GetStringUTFChars(env, dest, NULL);

    size_t in_len = 0;
    unsigned char *gz = read_file(tp, &in_len);
    if (!gz) {
        (*env)->ReleaseStringUTFChars(env, tarPath, tp);
        (*env)->ReleaseStringUTFChars(env, dest, dp);
        return -1;  /* 读不到 tar.gz */
    }

    size_t tar_len = 0;
    unsigned char *tar = gunzip_all(gz, in_len, &tar_len);
    free(gz);
    if (!tar) {
        (*env)->ReleaseStringUTFChars(env, tarPath, tp);
        (*env)->ReleaseStringUTFChars(env, dest, dp);
        return -2;  /* gunzip 失败 */
    }

    ensure_dir(dp);
    int files = extract_tar(tar, tar_len, dp);
    free(tar);

    (*env)->ReleaseStringUTFChars(env, tarPath, tp);
    (*env)->ReleaseStringUTFChars(env, dest, dp);
    return files > 0 ? files : -3;
}
