/* Original Keal-VM implementation. Values are read from explicitly listed
 * guest files. No Android host property APIs, environment-value fallbacks or
 * fabricated build values are used. This is an immutable process-local view. */
#define _GNU_SOURCE 1
#include "guest_property_store.h"
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

static char *trim(char *p) {
    while (isspace((unsigned char)*p)) p++;
    size_t n = strlen(p);
    while (n && isspace((unsigned char)p[n - 1])) p[--n] = 0;
    return p;
}

void guest_properties_free(guest_property_store *s) {
    if (!s) return;
    for (size_t i = 0; i < s->count; i++) {
        free(s->items[i].key); free(s->items[i].value); free(s->items[i].source);
    }
    free(s->items);
    memset(s, 0, sizeof(*s));
}

const guest_property *guest_property_find(const guest_property_store *s, const char *key) {
    if (!s || !key) return NULL;
    for (size_t i = 0; i < s->count; i++)
        if (!strcmp(s->items[i].key, key)) return &s->items[i];
    return NULL;
}

static int put(guest_property_store *s, const char *key, const char *value,
               const char *source, unsigned line) {
    if (!*key || strlen(key) > 191 || strlen(value) > 4095) return -1;
    guest_property *existing = (guest_property *)guest_property_find(s, key);
    char *v = strdup(value), *origin = strdup(source), *k = existing ? NULL : strdup(key);
    if (!v || !origin || (!existing && !k)) { free(v); free(origin); free(k); return -1; }
    if (!existing) {
        if (s->count >= 4096) { free(v); free(origin); free(k); return -1; }
        if (s->count == s->capacity) {
            size_t cap = s->capacity ? s->capacity * 2 : 128;
            guest_property *items = realloc(s->items, cap * sizeof(*items));
            if (!items) { free(v); free(origin); free(k); return -1; }
            s->items = items; s->capacity = cap;
        }
        existing = &s->items[s->count++];
        memset(existing, 0, sizeof(*existing));
        existing->key = k;
    }
    free(existing->value); free(existing->source);
    existing->value = v; existing->source = origin; existing->line = line;
    return 0;
}

static int safe_relative(const char *relative) {
    if (!relative || !*relative || *relative == '/') return 0;
    for (const char *p = relative; *p;) {
        const char *end = strchr(p, '/');
        size_t n = end ? (size_t)(end - p) : strlen(p);
        if (!n || (n == 1 && p[0] == '.') || (n == 2 && p[0] == '.' && p[1] == '.')) return 0;
        if (!end) break;
        p = end + 1;
    }
    return !strpbrk(relative, "\r\n");
}

static FILE *open_guest(const char *root, const char *relative) {
    if (!safe_relative(relative)) { errno = EINVAL; return NULL; }
    char candidate[PATH_MAX], resolved[PATH_MAX];
    int n = snprintf(candidate, sizeof(candidate), "%s/%s", root, relative);
    if (n < 0 || n >= (int)sizeof(candidate)) { errno = ENAMETOOLONG; return NULL; }
    if (!realpath(candidate, resolved)) return NULL;
    size_t len = strlen(root);
    if (strncmp(root, resolved, len) || resolved[len] != '/') { errno = EACCES; return NULL; }
    struct stat st;
    if (stat(resolved, &st) || !S_ISREG(st.st_mode)) { errno = EINVAL; return NULL; }
    return fopen(resolved, "r");
}

static int alias(guest_property_store *s, const char *target, const char *source) {
    if (guest_property_find(s, target)) return 0;
    const guest_property *p = guest_property_find(s, source);
    if (!p) return 0;
    char origin[PATH_MAX];
    snprintf(origin, sizeof(origin), "%s [alias:%s]", p->source, source);
    if (put(s, target, p->value, origin, p->line)) return -1;
    s->aliases++;
    return 0;
}

static int derive_aliases(guest_property_store *s) {
    /* Narrow file-backed normalization only: copy actual partition values.
     * This does not emulate init, generate new values or access host props. */
    const char *parts[] = {"product", "odm", "vendor", "system_ext", "system", NULL};
    const char *identity[] = {"brand", "device", "manufacturer", "model", "name", NULL};
    for (int k = 0; identity[k]; k++) for (int i = 0; parts[i]; i++) {
        char target[192], source[192];
        snprintf(target, sizeof(target), "ro.product.%s", identity[k]);
        snprintf(source, sizeof(source), "ro.product.%s.%s", parts[i], identity[k]);
        if (alias(s, target, source)) return -1;
    }
    const char *abi[] = {"abilist", "abilist32", "abilist64", NULL};
    const char *abi_parts[] = {"system", "vendor", "odm", NULL};
    for (int k = 0; abi[k]; k++) for (int i = 0; abi_parts[i]; i++) {
        char target[192], source[192];
        snprintf(target, sizeof(target), "ro.product.cpu.%s", abi[k]);
        snprintf(source, sizeof(source), "ro.%s.product.cpu.%s", abi_parts[i], abi[k]);
        if (alias(s, target, source)) return -1;
    }
    return alias(s, "ro.build.fingerprint", "ro.system.build.fingerprint");
}

int guest_properties_load(guest_property_store *s, const char *root, char *error, size_t cap) {
    guest_properties_free(s);
    char canonical[PATH_MAX];
    FILE *manifest = NULL, *file = NULL;
    const char *reason = "invalid guest root";
    if (!root || !realpath(root, canonical) || !strcmp(canonical, "/")) goto fail;
    reason = "guest property manifest is missing, unsafe or unreadable";
    manifest = open_guest(canonical, "system/etc/keal_vm-properties.files");
    if (!manifest) goto fail;
    char listline[PATH_MAX + 2], line[8192];
    while (fgets(listline, sizeof(listline), manifest)) {
        if (!strchr(listline, '\n') && !feof(manifest)) { reason = "manifest line too long"; goto fail; }
        char *relative = trim(listline);
        if (!*relative || *relative == '#') continue;
        if (++s->files > 32) { reason = "too many property files"; goto fail; }
        reason = "listed guest property file is missing or outside guest root";
        file = open_guest(canonical, relative);
        if (!file) goto fail;
        unsigned number = 0;
        while (fgets(line, sizeof(line), file)) {
            number++;
            if (!strchr(line, '\n') && !feof(file)) { reason = "property line too long"; goto fail; }
            char *key = trim(line);
            if (!*key || *key == '#') continue;
            char *equals = strchr(key, '=');
            if (!equals) continue;  /* Not an init import interpreter. */
            *equals = 0;
            key = trim(key);
            char *value = trim(equals + 1);
            if (put(s, key, value, relative, number)) { reason = "invalid/oversized property or allocation failure"; goto fail; }
        }
        if (ferror(file)) { reason = "property file read error"; goto fail; }
        fclose(file); file = NULL;
    }
    if (ferror(manifest) || !s->files || !s->count) { reason = "empty or unreadable property snapshot"; goto fail; }
    fclose(manifest); manifest = NULL;
    reason = "guest alias allocation failure";
    if (derive_aliases(s)) goto fail;
    if (error && cap) error[0] = 0;
    return 0;
fail:
    if (file) fclose(file);
    if (manifest) fclose(manifest);
    if (error && cap) snprintf(error, cap, "%s (errno=%d)", reason, errno);
    guest_properties_free(s);
    return -1;
}

int64_t guest_property_long(const guest_property *p, int64_t fallback) {
    if (!p || !p->value[0]) return fallback;
    char *end;
    errno = 0;
    long long n = strtoll(p->value, &end, 0);
    if (errno || end == p->value || *end) return fallback;
    return (int64_t)n;
}
int32_t guest_property_int(const guest_property *p, int32_t fallback) {
    int64_t n = guest_property_long(p, fallback);
    return n < INT32_MIN || n > INT32_MAX ? fallback : (int32_t)n;
}
int guest_property_boolean(const guest_property *p, int fallback) {
    if (!p) return fallback;
    const char *v = p->value;
    if (!strcasecmp(v, "1") || !strcasecmp(v, "true") || !strcasecmp(v, "y") ||
        !strcasecmp(v, "yes") || !strcasecmp(v, "on")) return 1;
    if (!strcasecmp(v, "0") || !strcasecmp(v, "false") || !strcasecmp(v, "n") ||
        !strcasecmp(v, "no") || !strcasecmp(v, "off")) return 0;
    return fallback;
}
