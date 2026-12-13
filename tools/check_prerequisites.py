#!/usr/bin/env python3
"""Read-only local prerequisite audit. Does not download, sign or build anything."""
from pathlib import Path
import argparse,json,os,shutil,sys
R=Path(__file__).resolve().parents[1]
def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('mode',choices=['manual','regression']);a=p.parse_args()
 sdk=Path(os.environ.get('ANDROID_SDK_ROOT',str(R/'.toolchain/android-sdk'))) if a.mode=='manual' else R/'.toolchain/android-sdk'
 ndk=sdk/'ndk/30.0.15729638/toolchains/llvm/prebuilt/linux-arm64';bt=sdk/'build-tools/35.0.0'
 needed=[sdk/'platforms/android-35/android.jar',ndk/'bin/aarch64-linux-android35-clang',ndk/'sysroot/usr/lib/aarch64-linux-android/libz.a',bt/'lib/d8.jar',bt/'lib/apksigner.jar',bt/'zipalign',R/'.toolchain/kotlin-2.1.20/kotlin-compiler-embeddable-2.1.20.jar',R/'.toolchain/kotlin-2.1.20/kotlin-stdlib-2.0.21.jar']
 assets=R/'host-app/src/main/assets'
 needed += [assets/n for n in ['boot-rootfs.tar.gz','graphics-supplement.tar.gz','guest-apps.tar.gz']]
 if a.mode=='regression':needed += [assets/'apex-supplement.tar.gz',R/'build-manual/Keal-VM-signed.apk',R/'tests/fixtures/external/baseline-v9.apk',R/'diagnostics/linker-path-20261130/packaged-root/system/framework/framework.jar']
 else:needed += [R/'.keys/debug.keystore']
 image=R/'redroid15/fullroot'
 needed += [image/n for n in ['system/bin/installd','system/bin/surfaceflinger','system/bin/bootanimation','system/bin/bootstrap/linker64','system/bin/app_process64','vendor/bin/hw/android.hardware.health-service.example','vendor/bin/hw/android.hardware.power-service.example','apex/com.android.art/lib64/libc++.so','apex/com.android.art/lib64/libnativehelper.so','apex/com.android.art/lib64/libsigchain.so']]
 missing=[str(x) for x in needed if not x.is_file()]
 for name in ['python3','bash','java','javac','rustc','readelf','nm']:
  if not shutil.which(name):missing.append('PATH executable: '+name)
 aapt2=os.environ.get('AAPT2','aapt2')
 if not shutil.which(aapt2):missing.append('PATH executable or AAPT2: '+aapt2)
 for name in ['boot','graphics','guest-apps']:
  path=assets/({'boot':'boot-rootfs.tar.gz','graphics':'graphics-supplement.tar.gz','guest-apps':'guest-apps.tar.gz'}[name]);meta=assets/(name+'-runtime.properties')
  if path.is_file() and meta.is_file():
   props=dict(line.split('=',1) for line in meta.read_text().splitlines() if '=' in line)
   if path.stat().st_size!=int(props['archive.bytes']):missing.append('archive size mismatch: '+str(path))
 result={'mode':a.mode,'success':not missing,'missing_or_invalid':missing,'scope':'existence/size audit only; not compiler ABI, archive hash, build or boot verification'}
 print(json.dumps(result,indent=2))
 if missing:print('Source-only snapshot: see docs/BUILDING.md. No fixtures or build outputs were changed.',file=sys.stderr)
 return 0 if not missing else 2
if __name__=='__main__':raise SystemExit(main())
