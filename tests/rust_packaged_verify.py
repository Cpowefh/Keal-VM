#!/usr/bin/env python3
"""Verify the signed migration APK and exercise its exact decoder, no boot."""
from pathlib import Path
import hashlib,json,os,re,shutil,subprocess,sys,tarfile,time,zipfile
R=Path(__file__).resolve().parents[1];D=R/'diagnostics/review-20261212-rust-memory';N=D/'packaged-native';N.mkdir(parents=True,exist_ok=True)
SDK=R/'.toolchain/android-sdk';BT=SDK/'build-tools/35.0.0';NDK=SDK/'ndk/30.0.15729638/toolchains/llvm/prebuilt/linux-arm64'
APK=R/'build-manual/Keal-VM-signed.apk'
result={'environment':'Termux development UID; NOT App UID acceptance','Android_boot_verified':False,'App_install_or_launch_performed':False}
def digest(path):
 with Path(path).open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def run(tag,args,timeout=180):
 with (D/(tag+'.log')).open('wb') as log:subprocess.run(list(map(str,args)),cwd=R,stdout=log,stderr=subprocess.STDOUT,check=True,timeout=timeout)
 return (D/(tag+'.log')).read_text(errors='replace')
try:
 signature=run('verify-v49-signature',['java','-jar',BT/'lib/apksigner.jar','verify','--verbose','--print-certs',APK])
 assert 'Verified using v3 scheme (APK Signature Scheme v3): true' in signature
 assert '2c81f439c59bc1d5163b0775d9e01313976554ebbf6d5511399396cdb48b4bf6' in signature
 run('verify-v49-alignment',[BT/'zipalign','-c','-P','16','4',APK])
 badging=run('verify-v49-manifest',['aapt2','dump','badging',APK])
 assert "package: name='keal.vm'" in badging,"Wrong Android applicationId; identity migration not present"
 assert "application-label:'Keal-VM'" in badging,"Wrong visible application name"
 configuration=(R/'host-app/build.gradle').read_text()
 code=re.search(r'(?m)^\s*versionCode\s+(\d+)',configuration).group(1)
 name=re.search(r'(?m)^\s*versionName\s+"([^"]+)"',configuration).group(1)
 assert f"versionCode='{code}'" in badging and f"versionName='{name}'" in badging
 result.update(apk=str(APK),apk_sha256=digest(APK),apk_bytes=APK.stat().st_size,signature_v3=True,original_signer=True,zipalign_16KiB=True)
 with zipfile.ZipFile(APK) as z:
  assert z.testzip() is None
  for name in ['libkeal_vm.so','libguestboot.so','libkeal_vm_helloworld.so']:
   path=N/name;path.write_bytes(z.read('lib/arm64-v8a/'+name));path.chmod(0o700)
   assert digest(path)==digest(R/'build-manual/lib/arm64-v8a'/name)
   dynamic=subprocess.check_output(['readelf','-d',str(path)],text=True)
   symbols=subprocess.check_output(['nm','-D',str(path)],text=True)
   assert 'Shared library: [libc.so]' in dynamic
   assert not any(x in dynamic for x in ['libunwind','libtermux','libandroid-support','RPATH','RUNPATH'])
   assert ' U rust_eh_personality' not in symbols
   needed={'libkeal_vm.so':['keal_vm_decode_boot_archive','keal_vm_display_dimensions','keal_vm_publish_noreplace_rust'],'libguestboot.so':['keal_vm_normalize_path','keal_vm_display_dimensions','keal_vm_installd_owner_permitted']}.get(name,[])
   assert all(' T '+s+'\n' in symbols for s in needed)
   (D/('packaged-'+name+'-elf.txt')).write_text(dynamic+'\n'+symbols)
  hello=run('packaged-hello',[N/'libkeal_vm_helloworld.so'])
  assert 'Hello World from Rust on Android Bionic' in hello
  assets=[i.filename for i in z.infolist() if i.filename.startswith('assets/')]
  for name in assets:
   with z.open(name) as f:assert hashlib.file_digest(f,'sha256').hexdigest()==digest(R/'host-app/src/main'/name)
  originals={'libguestlinker.so':'system/bin/bootstrap/linker64','libguestapp_process.so':'system/bin/app_process64','libguesthealthservice.so':'vendor/bin/hw/android.hardware.health-service.example','libguestsurfaceflinger.so':'system/bin/surfaceflinger','libguestbootanimation.so':'system/bin/bootanimation','libguestinstalld.so':'system/bin/installd','libguestpowerservice.so':'vendor/bin/hw/android.hardware.power-service.example',**{x:'apex/com.android.art/lib64/'+x for x in ['libc++.so','libnativehelper.so','libsigchain.so']}}
  for name,relative in originals.items():
   assert hashlib.sha256(z.read('lib/arm64-v8a/'+name)).hexdigest()==digest(R/'redroid15/fullroot'/relative),name
 result.update(packaged_ELF_symbols_and_dependencies=True,payload_assets_unchanged=len(assets),original_guest_ELFs_unchanged=len(originals))
 run('packaged-unpack-cli-compile',[NDK/'bin/aarch64-linux-android35-clang','-std=c11','-D_GNU_SOURCE','-O2',R/'tests/rust_unpack_packaged_cli.c','-ldl','-o',N/'unpack-cli'])
 root=D/('full-payload-'+str(time.time_ns()));root.mkdir()
 standalone_root=D/('full-payload-standalone-'+str(time.time_ns()));standalone_root.mkdir()
 archive=R/'host-app/src/main/assets/boot-rootfs.tar.gz'
 text=run('packaged-full-payload-unpack',[N/'unpack-cli',N/'libkeal_vm.so',archive,root,'96'],300)
 standalone=run('standalone-full-payload-unpack',[D/'native/unpack-cli',archive,standalone_root,'96'],300)
 files=0;total=0
 with tarfile.open(archive,'r|gz') as tar:
  for member in tar:
   path=root/member.name
   if member.isdir():assert path.is_dir();continue
   assert member.isfile(),member.name
   with tar.extractfile(member) as f:expected=hashlib.file_digest(f,'sha256').hexdigest()
   assert digest(path)==expected and digest(standalone_root/member.name)==expected,member.name
   assert path.stat().st_mode&0o777==(0o500 if member.mode&0o111 else 0o400)
   files+=1;total+=member.size
 assert len([p for p in root.rglob('*') if p.is_file()])==files
 result.update(exact_packaged_decoder_full_payload_verified=True,full_payload_files=files,full_payload_bytes=total,standalone_full_payload_absolute_AS_cap_MiB=96,packaged_decoder_additional_AS_budget_MiB=96,standalone_full_payload_output=standalone,full_payload_output=text)
 # Unique owned fixture only. Remove extracted duplicates after all hashes pass.
 assert root.parent==D and root.name.startswith('full-payload-') and not root.is_symlink()
 shutil.rmtree(root)
 shutil.rmtree(standalone_root)
 result['success']=True
 print(json.dumps(result,indent=2))
except BaseException as error:result.update(success=False,error=repr(error));raise
finally:(D/'packaged-result.json').write_text(json.dumps(result,indent=2))
