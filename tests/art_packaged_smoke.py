#!/usr/bin/env python3
"""Run the shipped APK's guest ELFs against its natively extracted payload.

This is a workspace regression, not a claim about SELinux on the Android app.
A nonzero full-VM result is recorded explicitly even when linker checks pass.
"""
import argparse
import json
import pathlib
import resource
import subprocess
import zipfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
DIAG = ROOT / "diagnostics/linker-path-20261130"
parser = argparse.ArgumentParser()
parser.add_argument("--guest-root", type=pathlib.Path, default=DIAG / "packaged-root")
GUEST = parser.parse_args().guest_root
NATIVE = DIAG / "apk-native"
resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
NATIVE.mkdir(exist_ok=True)

with zipfile.ZipFile(ROOT / "build-manual/Keal-VM-signed.apk") as apk:
    assert apk.testzip() is None
    for name in apk.namelist():
        if name.startswith("lib/arm64-v8a/") and name.endswith(".so"):
            target = NATIVE / pathlib.Path(name).name
            target.write_bytes(apk.read(name))
            target.chmod(0o755)
    dex = DIAG / "HelloGuest.dex"
    if dex.exists(): dex.unlink()
    with dex.open("wb") as stream:
        dex.chmod(0o444)
        stream.write(apk.read("assets/HelloGuest.dex"))
assert (GUEST / "art-runtime-version.txt").read_text().strip() == "20261130-property-jni-v7"

core_jars = [
    "/apex/com.android.art/javalib/" + j + ".jar"
    for j in ("core-oj", "core-libart", "okhttp", "bouncycastle", "apache-xml")
] + [
    "/apex/com.android.conscrypt/javalib/conscrypt.jar",
    "/apex/com.android.i18n/javalib/core-icu4j.jar",
]
for jar in core_jars:
    with zipfile.ZipFile(str(GUEST) + jar) as archive:
        assert any(n.startswith("classes") and n.endswith(".dex") for n in archive.namelist())

libdirs = [NATIVE] + [
    GUEST / directory for directory in (
        "apex/com.android.art/lib64", "apex/com.android.runtime/lib64/bionic",
        "apex/com.android.os.statsd/lib64", "apex/com.android.i18n/lib64",
        "apex/com.android.conscrypt/lib64", "system/lib64/bootstrap", "system/lib64"
    )
]
# Independent test setup; the JNI integration test also exercises the actual
# production C config writer rather than relying solely on this fixture.
config = DIAG / "packaged_ld.config.txt"
names = ["keal_vm_guest", "system", "com_android_art", "com_android_i18n",
         "com_android_conscrypt", "com_android_runtime"]
properties = ["dir.keal_vm = " + str(NATIVE), "[keal_vm]",
              "additional.namespaces = " + ",".join(names),
              "namespace.default.isolated = true", "namespace.default.visible = true",
              "namespace.default.search.paths = " + ":".join(map(str, libdirs)),
              "namespace.default.permitted.paths = " + ":".join(map(str, [GUEST, NATIVE, DIAG]))]
for name in names:
    properties += [f"namespace.{name}.isolated = true", f"namespace.{name}.visible = true",
                   f"namespace.{name}.permitted.paths = " + ":".join(map(str, [GUEST, NATIVE, DIAG])),
                   f"namespace.{name}.links = default",
                   f"namespace.{name}.link.default.allow_all_shared_libs = true"]
config.write_text("\n".join(properties) + "\n")

env = {
    "LD_LIBRARY_PATH": ":".join(map(str, libdirs)),
    "LD_PRELOAD": str(NATIVE / "libguestdiag.so"),
    "LD_CONFIG_FILE": str(config),
    "KEAL_VM_REQUIRE_GUEST_NAMESPACE": "1",
    "KEAL_VM_GUEST_ROOT": str(GUEST),
    "KEAL_VM_NATIVE_LIB_DIR": str(NATIVE),
    "BOOTCLASSPATH": ":".join(str(GUEST) + j for j in core_jars),
    "PATH": "/usr/bin:/bin", "HOME": str(DIAG), "TMPDIR": str(DIAG),
    "TZ": "UTC", "LANG": "C.UTF-8", "ANDROID_LOG_TAGS": "*:i",
}
for key, value in (
    ("ANDROID_ROOT", "/system"), ("ANDROID_DATA", "/data"),
    ("ANDROID_ART_ROOT", "/apex/com.android.art"),
    ("ANDROID_RUNTIME_ROOT", "/apex/com.android.runtime"),
    ("ANDROID_I18N_ROOT", "/apex/com.android.i18n"),
    ("ANDROID_TZDATA_ROOT", "/apex/com.android.tzdata"),
    ("ANDROID_CONSCRYPT_ROOT", "/apex/com.android.conscrypt"),
    ("ART_APEX_DATA", "/data/misc/apexdata/com.android.art"),
):
    env[key] = str(GUEST) + value
for directory in ("data/local/tmp", "data/dalvik-cache/arm64", "data/misc/apexdata/com.android.art"):
    (GUEST / directory).mkdir(exist_ok=True, parents=True)

vm = str(NATIVE / "libguestdalvikvm.so")
tests = [
    ("list", ["--list", vm]),
    ("help", [vm, "-help"]),
    ("smoke", [vm, "-Xbootclasspath:" + env["BOOTCLASSPATH"],
               "-Xbootclasspath-locations:" + ":".join(core_jars),
               "-Ximage:" + str(GUEST) + "/data/keal_vm-no-image.art",
               "-Xnoimage-dex2oat", "-Xusejit:false", "-Xint",
               "-cp", str(DIAG / "HelloGuest.dex"), "HelloGuest"]),
]
results = []
for tag, args in tests:
    try:
        process = subprocess.run([str(NATIVE / "libguestlinker.so")] + args,
                                 env=env, capture_output=True, text=True, timeout=12)
    except subprocess.TimeoutExpired:
        results.append({"test": tag, "timeout": True, "passed": False})
        print(tag, "TIMEOUT")
        if tag != "smoke":
            raise
        continue
    (DIAG / f"packaged-{tag}.stdout").write_text(process.stdout)
    (DIAG / f"packaged-{tag}.stderr").write_text(process.stderr)
    passed = process.returncode == 0
    if tag == "smoke":
        passed = passed and "HELLO_GUEST_ART_OK" in process.stdout.splitlines()
    results.append({"test": tag, "returncode": process.returncode, "passed": passed})
    print("PACKAGED", tag, "returncode=", process.returncode, "passed=", passed)
    print((process.stdout if tag == "list" else process.stderr)[:2200])
    if tag != "smoke":
        assert passed, (tag, process.stderr)
    if tag == "list":
        assert "libvcxx.so" not in process.stdout
        assert process.stdout.count("\tlibc++.so =>") == 1
        assert str(NATIVE / "libc++.so") in process.stdout
        assert "/redroid15/fullroot/" not in process.stdout
    if tag == "help":
        assert "GUEST_DIAG" in process.stderr
        assert str(NATIVE / "libc++.so") in process.stderr
        assert "guest=present system=present art=present" in process.stderr
        assert "GUEST_PROVENANCE phase=start" in process.stderr
        assert "outside=0" in process.stderr
(DIAG / "packaged-results.json").write_text(json.dumps(results, ensure_ascii=False, indent=2))
print("RESULTS:", results)
