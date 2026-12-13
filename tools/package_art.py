#!/usr/bin/env python3
"""Package the standalone ART/core-dex baseline, not a complete Android boot.
Original guest ELF files are retained; optional framework NDK libraries are lazy.
"""
from pathlib import Path
import os, tarfile, shutil

F = str(Path(__file__).resolve().parents[1] / 'redroid15/fullroot')
OUT = str(Path(__file__).resolve().parents[1] / 'host-app/src/main/assets/art-rootfs.tar.gz')
TMP = str(Path(__file__).resolve().parents[1] / 'build-assets/artpack')
shutil.rmtree(TMP, ignore_errors=True)
os.makedirs(TMP, exist_ok=True)

def add(src, rel):
    """复制文件/目录到 TMP 下的 rel 路径"""
    s = os.path.join(F, src)
    d = os.path.join(TMP, rel)
    os.makedirs(os.path.dirname(d), exist_ok=True)
    if os.path.isdir(s):
        shutil.copytree(s, d, dirs_exist_ok=True)
    elif os.path.isfile(s):
        shutil.copy2(s, d)

# 1. ART apex: bin/dalvikvm64 + lib64 全部
add("apex/com.android.art/bin/dalvikvm64", "apex/com.android.art/bin/dalvikvm64")
add("apex/com.android.art/lib64", "apex/com.android.art/lib64")

# 2. statsd apex lib64（libstatspull/libstatssocket）
add("apex/com.android.os.statsd/lib64", "apex/com.android.os.statsd/lib64")

# 3. runtime apex bionic libc/libdl/libm + linker
add("apex/com.android.runtime/lib64/bionic", "apex/com.android.runtime/lib64/bionic")
add("apex/com.android.runtime/bin/linker64", "apex/com.android.runtime/bin/linker64")

# 4. system/lib64 里 ART 需要的库
for lib in ["liblog.so", "libz.so", "heapprofd_client_api.so",
            "libartpalette-system.so",  # dlopen-ed by libartpalette, not DT_NEEDED
            "libstatspull.so", "libstatssocket.so"]:
    p = f"system/lib64/{lib}"
    if os.path.exists(os.path.join(F, p)):
        add(p, p)

# NativeLoader reads these using ANDROID_ROOT (not ELF DT_NEEDED).
for config in ["public.libraries.txt", "llndk.libraries.txt", "sanitizer.libraries.txt"]:
    path = f"system/etc/{config}"
    if not os.path.isfile(os.path.join(F, path)):
        raise FileNotFoundError(path)
    add(path, path)

# Standalone core-only profile: NativeLoader must not eagerly load graphics,
# media and framework NDK stacks that this payload does not yet implement.
# Preserve the complete Android list for the later framework stage; nopreload
# is the loader's real configuration flag, not a fake library or symbol stub.
public = os.path.join(TMP, "system/etc/public.libraries.txt")
shutil.copy2(public, os.path.join(TMP, "system/etc/public.libraries.android-full.txt"))
eager = {"libc.so", "libdl.so", "libm.so", "liblog.so", "libnativehelper.so", "libz.so"}
with open(public) as stream:
    original_public = stream.read().splitlines()
profile = ["# Keal-VM standalone ART core profile; optional NDK libraries are not preloaded."]
for line in original_public:
    words = line.split("#", 1)[0].split()
    if words and words[0] not in eager and "nopreload" not in words:
        line = line.rstrip() + " nopreload"
    profile.append(line)
with open(public, "w") as stream:
    stream.write("\n".join(profile) + "\n")

# Original guest metadata for the read-only Java SystemProperties JNI view.
# Keep source bytes untouched; normalization aliases are documented in the reader.
property_files = [
    "system/build.prop", "system/system_ext/etc/build.prop", "vendor/build.prop",
    "vendor/vendor_dlkm/etc/build.prop", "vendor/odm_dlkm/etc/build.prop",
    "vendor/odm/etc/build.prop", "system/product/etc/build.prop"
]
for path in property_files:
    if not os.path.isfile(os.path.join(F, path)):
        raise FileNotFoundError(path)
    add(path, path)
with open(os.path.join(TMP, "system/etc/keal_vm-properties.files"), "w") as stream:
    stream.write("# Explicit guest build-property snapshot sources; ordered, last entry wins\n")
    stream.write("\n".join(property_files) + "\n")

# 5. Core dex must come from APEX javalib, not system/framework.
# The ART smoke test deliberately does not rely on partial boot images.
for jar in ["core-oj.jar", "core-libart.jar", "okhttp.jar",
            "bouncycastle.jar", "apache-xml.jar"]:
    p = f"apex/com.android.art/javalib/{jar}"
    if not os.path.isfile(os.path.join(F, p)):
        raise FileNotFoundError(p)
    add(p, p)
for apex, jar in [("com.android.conscrypt", "conscrypt.jar"),
                  ("com.android.i18n", "core-icu4j.jar")]:
    p = f"apex/{apex}/javalib/{jar}"
    if not os.path.isfile(os.path.join(F, p)):
        raise FileNotFoundError(p)
    add(p, p)

# Copy regular libraries only: absolute symlinks back to /system are not guest
# copies and would accidentally resolve against the host outside the sandbox.
for apex in ["com.android.conscrypt", "com.android.i18n"]:
    libdir = f"apex/{apex}/lib64"
    for lib in sorted(os.listdir(os.path.join(F, libdir))):
        src = os.path.join(F, libdir, lib)
        if os.path.isfile(src) and not os.path.islink(src) and lib != "libc++.so":
            add(f"{libdir}/{lib}", f"{libdir}/{lib}")
add("apex/com.android.i18n/etc/icu", "apex/com.android.i18n/etc/icu")
add("apex/com.android.tzdata/etc/tz", "apex/com.android.tzdata/etc/tz")

# Retain framework images for later experiments, but do not use one component
# as a standalone primary boot image in the minimal smoke test.
add("system/framework/arm64", "system/framework/arm64")

# 6. framework jars（bootclasspath 用）
for jar in ["framework.jar", "ext.jar", "telephony-common.jar",
            "voip-common.jar", "ims-common.jar", "apache-xml.jar",
            "bouncycastle.jar", "core-libart.jar"]:
    p = f"system/framework/{jar}"
    if os.path.exists(os.path.join(F, p)):
        add(p, p)

# Resolve DT_NEEDED transitively from guest files, not from the build host.
# This catches hidden dependencies such as libstatspull -> libbinder_ndk.
import re, subprocess
search_dirs = [
    "apex/com.android.art/lib64", "apex/com.android.runtime/lib64/bionic",
    "apex/com.android.os.statsd/lib64", "apex/com.android.i18n/lib64",
    "apex/com.android.conscrypt/lib64", "system/lib64/bootstrap", "system/lib64"
]

def guest_source(path):
    for _ in range(24):
        if not os.path.islink(path):
            return path if os.path.isfile(path) else None
        target = os.readlink(path)
        path = os.path.join(F, target.lstrip("/")) if target.startswith("/") else os.path.normpath(os.path.join(os.path.dirname(path), target))
    raise RuntimeError(f"symlink loop: {path}")

queue = [os.path.join(base, name) for base, _, names in os.walk(TMP) for name in names]
seen, added = set(), []
while queue:
    binary = queue.pop()
    if binary in seen:
        continue
    seen.add(binary)
    with open(binary, "rb") as stream:
        if stream.read(4) != b"\x7fELF":
            continue
    dynamic = subprocess.check_output(["readelf", "-d", binary], text=True)
    for soname in re.findall(r"\(NEEDED\).*?\[([^\]]+)\]", dynamic):
        existing = next((os.path.join(TMP, directory, soname) for directory in search_dirs
                         if os.path.isfile(os.path.join(TMP, directory, soname))), None)
        if existing:
            queue.append(existing)
            continue
        # ART's optional adb plugin has one dependency in the adbd APEX.
        # Flatten that dependency into the guest system/lib64 search directory;
        # do not accidentally depend on an unlisted runtime search location.
        for directory in search_dirs + ["apex/com.android.adbd/lib64"]:
            source = guest_source(os.path.join(F, directory, soname))
            if source:
                destdir = directory if directory in search_dirs else "system/lib64"
                destination = os.path.join(TMP, destdir, soname)
                os.makedirs(os.path.dirname(destination), exist_ok=True)
                shutil.copy2(source, destination)
                queue.append(destination)
                added.append(f"{destdir}/{soname}")
                break
        else:
            raise FileNotFoundError(f"Unresolved guest dependency {soname} needed by {binary}")
print(f"Transitive guest libraries added: {len(added)}")
for path in added:
    print("  " + path)

# Install-version marker; Java checks this even when the base rootfs exists.
with open(os.path.join(TMP, "art-runtime-version.txt"), "w") as marker:
    marker.write("20261130-property-jni-v7\n")

# Allow fast dependency/runtime checks on the staging tree before compression.
import sys
if "--stage-only" in sys.argv:
    print(f"Staged ART runtime: {TMP}")
    sys.exit(0)

# 打包
size = sum(os.path.getsize(os.path.join(r, f))
           for r, _, fs in os.walk(TMP) for f in fs)
print(f"uncompressed: {size/1048576:.1f}MB, files: "
      f"{sum(len(fs) for _,_,fs in os.walk(TMP))}")
with tarfile.open(OUT + ".tmp", "w:gz", compresslevel=3) as tf:
    tf.add(TMP, arcname=".")
os.replace(OUT + ".tmp", OUT)
print(f"asset: {OUT} ({os.path.getsize(OUT)/1048576:.1f}MB)")
