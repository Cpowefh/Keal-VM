#define _GNU_SOURCE 1
#include "../host-app/src/main/cpp/guest_property_store.h"
#include <assert.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void write_file(const char *path, const char *text) {
    FILE *f = fopen(path, "w"); assert(f);
    assert(fputs(text, f) >= 0); assert(fclose(f) == 0);
}

int main(int argc, char **argv) {
    assert(argc == 2);
    char root[PATH_MAX], system[PATH_MAX], etc[PATH_MAX], vendor[PATH_MAX];
    char manifest[PATH_MAX], props[PATH_MAX], extra[PATH_MAX], outside[PATH_MAX], escape[PATH_MAX];
    snprintf(root, sizeof(root), "%s/property-store-XXXXXX", argv[1]); assert(mkdtemp(root));
    snprintf(system, sizeof(system), "%s/system", root); assert(mkdir(system, 0700) == 0);
    snprintf(etc, sizeof(etc), "%s/system/etc", root); assert(mkdir(etc, 0700) == 0);
    snprintf(vendor, sizeof(vendor), "%s/vendor", root); assert(mkdir(vendor, 0700) == 0);
    snprintf(manifest, sizeof(manifest), "%s/system/etc/keal_vm-properties.files", root);
    snprintf(props, sizeof(props), "%s/system/build.prop", root);
    snprintf(extra, sizeof(extra), "%s/vendor/build.prop", root);
    snprintf(escape, sizeof(escape), "%s/system/escape.prop", root);
    snprintf(outside, sizeof(outside), "%s/outside-unit-property.prop", argv[1]);
    write_file(manifest, "# manifest\nsystem/build.prop\nvendor/build.prop\n");
    write_file(props,
        " # comment\nro.build.version.sdk = 37\n"
        "duplicate=first\nempty=\nhex=0x2a\nnegative=-9\n"
        "longmax=9223372036854775807\noverflow=9223372036854775808\n"
        "intoverflow=2147483648\ninvalid=7suffix\nyes=On\nno=FALSE\nunknown=maybe\n"
        "ro.product.system.model=system-model\nro.system.product.cpu.abilist64=fixture-abi\n"
        "ro.system.build.fingerprint=real-file-fingerprint\n");
    write_file(extra, "duplicate=last\nro.product.product.model=product-model\n");
    guest_property_store store = {0}; char error[512];
    assert(guest_properties_load(&store, root, error, sizeof(error)) == 0);
    assert(store.files == 2);
    assert(guest_property_int(guest_property_find(&store, "ro.build.version.sdk"), -1) == 37);
    assert(!strcmp(guest_property_find(&store, "duplicate")->value, "last"));
    assert(!strcmp(guest_property_find(&store, "duplicate")->source, "vendor/build.prop"));
    assert(guest_property_long(guest_property_find(&store, "longmax"), -1) == INT64_MAX);
    assert(guest_property_long(guest_property_find(&store, "overflow"), -17) == -17);
    assert(guest_property_int(guest_property_find(&store, "intoverflow"), -3) == -3);
    assert(guest_property_int(guest_property_find(&store, "hex"), -1) == 42);
    assert(guest_property_int(guest_property_find(&store, "negative"), -1) == -9);
    assert(guest_property_int(guest_property_find(&store, "invalid"), 19) == 19);
    assert(guest_property_int(guest_property_find(&store, "empty"), 28) == 28);
    assert(guest_property_long(NULL, 12345) == 12345);
    assert(guest_property_boolean(guest_property_find(&store, "yes"), 0) == 1);
    assert(guest_property_boolean(guest_property_find(&store, "no"), 1) == 0);
    assert(guest_property_boolean(guest_property_find(&store, "unknown"), 1) == 1);
    assert(guest_property_boolean(NULL, 0) == 0);
    assert(!strcmp(guest_property_find(&store, "ro.product.model")->value, "product-model"));
    assert(strstr(guest_property_find(&store, "ro.product.model")->source, "alias:ro.product.product.model"));
    assert(!strcmp(guest_property_find(&store, "ro.product.cpu.abilist64")->value, "fixture-abi"));
    assert(!strcmp(guest_property_find(&store, "ro.build.fingerprint")->value, "real-file-fingerprint"));
    setenv("host.fallback.key", "HOST_VALUE", 1);
    assert(!guest_property_find(&store, "host.fallback.key"));
    write_file(props, "ro.build.version.sdk=38\n");
    assert(guest_property_int(guest_property_find(&store, "ro.build.version.sdk"), -1) == 37);
    assert(guest_properties_load(&store, root, error, sizeof(error)) == 0);
    assert(guest_property_int(guest_property_find(&store, "ro.build.version.sdk"), -1) == 38);
    write_file(outside, "ro.build.version.sdk=999\n");
    write_file(manifest, "../outside-unit-property.prop\n");
    assert(guest_properties_load(&store, root, error, sizeof(error)) == -1);
    assert(store.count == 0 && !guest_property_find(&store, "ro.build.version.sdk"));
    assert(symlink(outside, escape) == 0);
    write_file(manifest, "system/escape.prop\n");
    assert(guest_properties_load(&store, root, error, sizeof(error)) == -1);
    assert(store.count == 0);
    assert(unlink(manifest) == 0);
    assert(guest_properties_load(&store, root, error, sizeof(error)) == -1);
    assert(store.count == 0);
    guest_properties_free(&store);
    unlink(escape); unlink(props); unlink(extra); unlink(outside);
    rmdir(etc); rmdir(system); rmdir(vendor); rmdir(root);
    puts("PASS: real source values 37/38 (not pinned 35), source provenance, ordered overrides, "
         "typed/default/overflow reads, file-derived aliases, immutable snapshot, no environment fallback, "
         "missing-manifest failure, traversal and symlink escape rejection, failed-load cleanup");
    return 0;
}
