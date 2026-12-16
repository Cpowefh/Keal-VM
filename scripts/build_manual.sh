#!/data/data/com.termux/files/usr/bin/bash
# Native Termux production build. No legacy simulated runtime in release.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SDK="${ANDROID_SDK_ROOT:-$ROOT/.toolchain/android-sdk}"
NDK="$SDK/ndk/30.0.15729638/toolchains/llvm/prebuilt/linux-arm64"
CC="$NDK/bin/aarch64-linux-android35-clang"
BT="$SDK/build-tools/35.0.0"
PLATFORM="$SDK/platforms/android-35/android.jar"
AAPT2="${AAPT2:-/data/data/com.termux/files/usr/bin/aapt2}"
CPP="$ROOT/host-app/src/main/cpp"
JAVA="$ROOT/host-app/src/main/java"
BUILD="$ROOT/build-manual"
KEYSTORE="$ROOT/.keys/debug.keystore"
DEV="${KEAL_VM_DEV_ASSETS:-0}"
RUSTC="${RUSTC:-$(command -v rustc || true)}"
export KEAL_VM_ROOT="$ROOT"
python3 "$ROOT/tools/check_prerequisites.py" manual
[ -f "$KEYSTORE" ] || { echo 'Original signing key missing; refusing a new identity' >&2; exit 1; }
chmod 700 "$ROOT/.keys";chmod 600 "$KEYSTORE"
python - <<'PY'
from pathlib import Path
import hashlib,os
p=Path(os.environ['KEAL_VM_ROOT'])/'host-app/src/main/assets'
m=dict(line.split('=',1) for line in (p/'boot-runtime.properties').read_text().splitlines() if '=' in line)
a=p/'boot-rootfs.tar.gz';assert m['version']=='20261213-keal-vm-boot-v1' and a.stat().st_size==int(m['archive.bytes'])
h=hashlib.sha256()
with a.open('rb') as f:
 for b in iter(lambda:f.read(1048576),b''):h.update(b)
assert h.hexdigest()==m['archive.sha256']
PY
rm -rf "$BUILD";mkdir -p "$BUILD"/{classes,dex,lib/arm64-v8a,res/values,apk,dev-classes,dev-dex}
printf '[0/6] Rust no-std payloads for Android Bionic\n'
[ -n "$RUSTC" ] && [ -x "$RUSTC" ] || { echo 'rustc 1.100.1 is required for the Rust payloads' >&2; exit 1; }
RUST_HOST_LIBRARY="$BUILD/lib/libkeal_vm_native_host.a"
RUST_GUEST_LIBRARY="$BUILD/lib/libkeal_vm_native_guest.a"
bash "$ROOT/scripts/build_rust_native.sh" host "$RUST_HOST_LIBRARY" "$NDK"
bash "$ROOT/scripts/build_rust_native.sh" guest "$RUST_GUEST_LIBRARY" "$NDK"
printf '[1/6] Real-runtime host, guest adapter and private broker\n'
SOURCES=("$CPP/vm_boot.c" "$CPP/vm_display.c" "$CPP/vm_boot_unpack.c" "$CPP/vm_atomic_publish.c")
if [ "$DEV" = 1 ];then SOURCES+=("$CPP/vm_art.c");fi
"$CC" -std=c11 -D_GNU_SOURCE -fPIC -shared -O2 -Wall -I"$CPP" "${SOURCES[@]}" "$RUST_HOST_LIBRARY" -Wl,--gc-sections -Wl,--no-undefined -landroid -lEGL "$NDK/sysroot/usr/lib/aarch64-linux-android/libz.a" -o "$BUILD/lib/arm64-v8a/libkeal_vm.so"
"$CC" -std=c11 -D_GNU_SOURCE -fPIC -shared -O2 -Wall "$CPP/guest_diagnostics.c" -ldl -llog -o "$BUILD/lib/arm64-v8a/libguestdiag.so"
"$CC" -std=c11 -D_GNU_SOURCE -fPIC -shared -O2 -Wall -I"$CPP" "$CPP/guest_boot_shim.c" "$CPP/guest_graphics_compat.c" "$CPP/guest_redroid_stream.c" "$CPP/guest_composer_aidl.c" "$CPP/guest_ashmem_compat.c" "$CPP/guest_property_store.c" "$CPP/private_binder_client.c" "$CPP/guest_property_context.c" "$CPP/guest_property_client.c" "$RUST_GUEST_LIBRARY" -Wl,--gc-sections -Wl,--no-undefined -ldl -L"$NDK/sysroot/usr/lib/aarch64-linux-android/35" -lbinder_ndk -o "$BUILD/lib/arm64-v8a/libguestboot.so"
"$CC" -std=c11 -D_GNU_SOURCE -O2 -Wall -I"$CPP" "$CPP/private_binder_broker.c" "$CPP/guest_property_context.c" "$CPP/guest_property_store.c" "$CPP/guest_property_service.c" -ldl -o "$BUILD/lib/arm64-v8a/libguestbinderbroker.so"
"$CC" -std=c11 -D_GNU_SOURCE -O2 -Wall -I"$CPP" "$CPP/guest_composer_service.c" -ldl -lbinder_ndk -L"$BUILD/lib/arm64-v8a" -lguestboot -o "$BUILD/lib/arm64-v8a/libguestcomposerservice.so"
"$CC" -std=c11 -D_GNU_SOURCE -O2 -Wall "$CPP/guest_suspend_control.c" -ldl -lbinder_ndk -o "$BUILD/lib/arm64-v8a/libguestsuspendservice.so"
IMAGE="$ROOT/redroid15/fullroot"
cp "$IMAGE/vendor/bin/hw/android.hardware.health-service.example" "$BUILD/lib/arm64-v8a/libguesthealthservice.so"
cp "$IMAGE/vendor/bin/hw/android.hardware.power-service.example" "$BUILD/lib/arm64-v8a/libguestpowerservice.so"
cp "$IMAGE/system/bin/installd" "$BUILD/lib/arm64-v8a/libguestinstalld.so"
cp "$IMAGE/system/bin/surfaceflinger" "$BUILD/lib/arm64-v8a/libguestsurfaceflinger.so"
cp "$IMAGE/system/bin/bootanimation" "$BUILD/lib/arm64-v8a/libguestbootanimation.so"
cp "$IMAGE/system/bin/bootstrap/linker64" "$BUILD/lib/arm64-v8a/libguestlinker.so"
cp "$IMAGE/system/bin/app_process64" "$BUILD/lib/arm64-v8a/libguestapp_process.so"
for name in libc++.so libnativehelper.so libsigchain.so;do cp "$IMAGE/apex/com.android.art/lib64/$name" "$BUILD/lib/arm64-v8a/$name";done
printf '[2/5] Miuix host UI, Compose compiler, Android libraries and resources\n'
export AAPT2
python3 "$ROOT/scripts/miuix_build.py"
MUI="$ROOT/.toolchain/miuix/artifacts"
IFS=: read -ra UI_JARS <<< "$(cat "$BUILD/miuix/classpath")"
find "$JAVA" -name '*.kt' ! -name 'ClockSpecVerifier.kt' > "$BUILD/sources.list"
[ -s "$BUILD/sources.list" ] || { echo 'Kotlin production sources missing' >&2; exit 1; }
bash "$ROOT/scripts/kotlinc.sh" -Xplugin="$MUI/compose-plugin.jar" -jvm-target 21 -classpath "$PLATFORM:$BUILD/classes:$(cat "$BUILD/miuix/classpath")" -d "$BUILD/classes" @"$BUILD/sources.list"
jar cf "$BUILD/miuix/host.jar" -C "$BUILD/classes" .
java -Xmx1200m -cp "$MUI/r8.jar" com.android.tools.r8.D8 --thread-count 2 --lib "$PLATFORM" --min-api 29 --output "$BUILD/dex" "$BUILD/miuix/host.jar" "${UI_JARS[@]}"
printf '[2b/5] Actual factory APEX catalog and original-framework Binder bootstrap\n'
mkdir -p "$BUILD/guest-classes" "$BUILD/guest-dex"
javac -source 8 -target 8 -classpath "$PLATFORM" -d "$BUILD/guest-classes" "$ROOT/guest-bootstrap/src/keal/vm/guest/KealBootstrap.java"
java -cp "$BT/lib/d8.jar" com.android.tools.r8.D8 --lib "$PLATFORM" --min-api 29 --output "$BUILD/guest-dex" $(find "$BUILD/guest-classes" -name '*.class')
python - "$BUILD" <<'APEXJAR'
from pathlib import Path
import sys,zipfile
b=Path(sys.argv[1])
with zipfile.ZipFile(b/'keal_vm-bootstrap-apex-v1.jar','w',compression=zipfile.ZIP_STORED) as z:
 info=zipfile.ZipInfo('classes.dex',(1980,1,1,0,0,0));info.compress_type=zipfile.ZIP_STORED;info.external_attr=0o444<<16
 z.writestr(info,(b/'guest-dex/classes.dex').read_bytes())
APEXJAR
python "$ROOT/tools/package_apex.py" --bootstrap-jar "$BUILD/keal_vm-bootstrap-apex-v1.jar" --aapt2 "$AAPT2"
printf '[4/5] Whitelisted production payload (legacy prototype assets excluded)\n'
if [ "$DEV" = 1 ];then
 cp "$IMAGE/apex/com.android.art/bin/dalvikvm64" "$BUILD/lib/arm64-v8a/libguestdalvikvm.so"
 "$CC" -std=c11 -D_GNU_SOURCE -fPIC -shared -O2 -Wall -I"$CPP" "$CPP/guest_framework_jni.c" "$CPP/guest_property_store.c" -ldl -o "$BUILD/lib/arm64-v8a/libguestframeworkjni.so"
 "$CC" -std=c11 -D_GNU_SOURCE -fPIC -shared -O2 -Wall -I"$CPP" "$CPP/guest_clock_jni.c" "$CPP/guest_clock_source.c" -ldl -o "$BUILD/lib/arm64-v8a/libguestclockjni.so"
 for TEST in HelloGuest FrameworkProbe ClockProbe;do
  javac -source 8 -target 8 -classpath "$PLATFORM" -d "$BUILD/dev-classes" "$ROOT/tests/$TEST.java"
  mkdir -p "$BUILD/dev-dex/$TEST"
  java -cp "$BT/lib/d8.jar" com.android.tools.r8.D8 --lib "$PLATFORM" --min-api 29 --output "$BUILD/dev-dex/$TEST" "$BUILD/dev-classes/$TEST.class"
 done
fi
python - "$ROOT" "$BUILD" "$DEV" <<'PY'
from pathlib import Path
import sys,zipfile
r,b=map(Path,sys.argv[1:3]);dev=sys.argv[3]=='1'
with zipfile.ZipFile(b/'apk/keal_vm-unaligned.apk','a') as z:
 if not (b/'dex/classes.dex').is_file():raise RuntimeError('Host DEX missing')
 for p in sorted((b/'dex').glob('classes*.dex')):z.write(p,p.name)
 with zipfile.ZipFile(b/'miuix/services.zip') as services:
  for name in services.namelist():z.writestr(name,services.read(name))
 for p in sorted((b/'lib/arm64-v8a').glob('*.so')):z.write(p,'lib/arm64-v8a/'+p.name)
 for name in ['boot-rootfs.tar.gz','boot-runtime.properties','apex-supplement.tar.gz','apex-runtime.properties','graphics-supplement.tar.gz','graphics-runtime.properties','graphics-manifest.json','guest-apps.tar.gz','guest-apps-runtime.properties','guest-apps-manifest.json']:z.write(r/'host-app/src/main/assets'/name,'assets/'+name)
 if dev:
  z.write(r/'host-app/src/main/assets/art-rootfs.tar.gz','assets/art-rootfs.tar.gz')
  for name in ['HelloGuest','FrameworkProbe','ClockProbe']:z.write(b/'dev-dex'/name/'classes.dex','assets/'+name+'.dex')
  z.write(r/'host-app/src/main/assets/clock-native-spec.properties','assets/clock-native-spec.properties')
PY
printf '[5/5] Actual alignment and original signing identity\n'
"$BT/zipalign" -f -P 16 4 "$BUILD/apk/keal_vm-unaligned.apk" "$BUILD/apk/Keal-VM.apk"
java -jar "$BT/lib/apksigner.jar" sign --ks "$KEYSTORE" --ks-pass pass:android --key-pass pass:android --out "$BUILD/Keal-VM-signed.apk" "$BUILD/apk/Keal-VM.apk"
java -jar "$BT/lib/apksigner.jar" verify --verbose "$BUILD/Keal-VM-signed.apk"
"$BT/zipalign" -c -P 16 4 "$BUILD/Keal-VM-signed.apk"
ls -lh "$BUILD/Keal-VM-signed.apk"
