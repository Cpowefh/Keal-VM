#!/usr/bin/env python3
"""Verify an actual signed production APK locally; never install/launch an App."""
from pathlib import Path
import argparse,hashlib,io,json,os,re,subprocess,sys,tarfile,zipfile
R=Path(__file__).resolve().parents[1]
ASSET_NAMES={'boot-rootfs.tar.gz','boot-runtime.properties','apex-supplement.tar.gz','apex-runtime.properties','graphics-supplement.tar.gz','graphics-runtime.properties','graphics-manifest.json','guest-apps.tar.gz','guest-apps-runtime.properties','guest-apps-manifest.json'}
NATIVE_NAMES={'libkeal_vm.so','libguestdiag.so','libguestboot.so','libguestbinderbroker.so','libguestlinker.so','libguestapp_process.so','libc++.so','libnativehelper.so','libsigchain.so','libguestcomposerservice.so','libguestsurfaceflinger.so','libguestbootanimation.so','libguestsuspendservice.so','libguesthealthservice.so','libguestinstalld.so','libguestpowerservice.so','libandroidx.graphics.path.so'}
def digest(p):
 with Path(p).open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--apk',type=Path,default=R/'build-manual/Keal-VM-signed.apk');p.add_argument('--work-dir',type=Path,required=True);a=p.parse_args()
 apk=a.apk.resolve();w=a.work_dir.resolve();w.mkdir(parents=True,exist_ok=False)
 bt=R/'.toolchain/android-sdk/build-tools/35.0.0';assets=R/'host-app/src/main/assets';result={'success':False,'desktop_verified':'no','apk':str(apk),'App_installed_or_launched':False,'full_Android_boot_verified':False,'scope':'actual signed APK signature, contents, identity, JNI/ELF and APEX/bootstrap verification; no App UID runtime acceptance'}
 def run(tag,args,timeout=240):
  proc=subprocess.run(list(map(str,args)),cwd=R,capture_output=True,text=True,timeout=timeout)
  (w/(tag+'.log')).write_text(proc.stdout+proc.stderr)
  if proc.returncode:raise RuntimeError(tag+' failed: '+str(proc.returncode)+'; see '+str(w/(tag+'.log')))
  return proc.stdout+proc.stderr
 try:
  result.update(apk_sha256=digest(apk),apk_bytes=apk.stat().st_size)
  signature=run('signature',['java','-jar',bt/'lib/apksigner.jar','verify','--verbose','--print-certs',apk])
  cert=re.search(r'Signer #1 certificate SHA-256 digest: ([0-9a-f]{64})',signature);assert cert and cert[1]=='2c81f439c59bc1d5163b0775d9e01313976554ebbf6d5511399396cdb48b4bf6','unexpected original signer'
  assert 'Verified using v3 scheme (APK Signature Scheme v3): true' in signature
  run('alignment',[bt/'zipalign','-c','-P','16','4',apk]);result.update(signature_v3=True,original_signer_sha256=cert[1],zipalign_16KiB=True)
  badge=run('badging',['aapt2','dump','badging',apk]);cfg=(R/'host-app/build.gradle').read_text()
  sys.path.insert(0,str(R/'scripts'))
  from miuix_build import host_identity
  _,app_id,name,code=host_identity(cfg)
  for wanted in [f"package: name='{app_id}'",f"versionCode='{code}'",f"versionName='{name}'","application-label:'Keal-Vm'","launchable-activity: name='keal.vm.MainActivity'","native-code: 'arm64-v8a'"]:assert wanted in badge,wanted
  result.update(applicationId=app_id,application_label='Keal-Vm',version_code=int(code),version_name=name)
  n=w/'native';n.mkdir();hashes={}
  with zipfile.ZipFile(apk) as z:
   assert len(z.namelist())==len(set(z.namelist())),'duplicate ZIP names';assert z.testzip() is None,'ZIP CRC error'
   actual={x.removeprefix('assets/') for x in z.namelist() if x.startswith('assets/')};assert actual==ASSET_NAMES,actual
   native={x.removeprefix('lib/arm64-v8a/') for x in z.namelist() if x.startswith('lib/arm64-v8a/')};assert native==NATIVE_NAMES,native
   assert not any(x.startswith('lib/') and not x.startswith('lib/arm64-v8a/') for x in z.namelist())
   for name in sorted(actual):
    with z.open('assets/'+name) as f:h=hashlib.file_digest(f,'sha256').hexdigest()
    assert h==digest(assets/name),'APK asset differs from current inputs: '+name;hashes[name]=h
   for role,file in [('boot','boot-rootfs.tar.gz'),('apex','apex-supplement.tar.gz'),('graphics','graphics-supplement.tar.gz'),('guest-apps','guest-apps.tar.gz')]:
    meta=dict(x.split('=',1) for x in z.read('assets/'+role+'-runtime.properties').decode().splitlines() if '=' in x)
    assert hashes[file]==meta['archive.sha256'] and z.getinfo('assets/'+file).file_size==int(meta['archive.bytes'])
    if role in ('graphics','guest-apps'):assert hashes[role+'-manifest.json']==meta['manifest.sha256']
   for name in sorted(native):
    file=n/name
    with z.open('lib/arm64-v8a/'+name) as f,file.open('wb') as out:
     import shutil
     shutil.copyfileobj(f,out)
    file.chmod(0o700);assert digest(file)==digest(R/'build-manual/lib/arm64-v8a'/name)
   dex_files={x for x in z.namelist() if re.fullmatch(r'classes[0-9]*[.]dex',x)}
   assert dex_files=={x.name for x in (R/'build-manual/dex').glob('classes*.dex')}
   for dex_file in dex_files:
    with z.open(dex_file) as f:assert hashlib.file_digest(f,'sha256').hexdigest()==digest(R/'build-manual/dex'/dex_file)
   (w/'classes.dex').write_bytes(z.read('classes.dex'))
  result.update(asset_sha256=hashes,production_only_assets=True,native_modules=len(NATIVE_NAMES),all_packaged_files_match_build=True)
  deps={};symbols={}
  for name in sorted(NATIVE_NAMES):
   dyn=run('elf-'+name,['readelf','-d',n/name]);deps[name]=re.findall(r'Shared library: \[([^\]]+)\]',dyn)
   assert not any(x in dyn for x in ['RUNPATH','RPATH','libtermux','libandroid-support']),name
   # Guest ART's unchanged libsigchain legitimately needs libunwindstack.
   # Check the exact Rust unwind runtime name only for our two native modules.
   if name in ('libkeal_vm.so','libguestboot.so'):
    assert not any(x in ('libunwind.so','libunwind.so.1') for x in deps[name]),name
   symbols[name]=run('symbols-'+name,['nm','-D','--defined-only',n/name])
  methods=set(re.findall(r'external fun (\w+)\(',(R/'host-app/src/main/java/keal/vm/GuestRuntime.kt').read_text()))
  assert set(re.findall(r'Java_keal_vm_GuestRuntime_(\w+)',symbols['libkeal_vm.so']))==methods
  assert 'Java_keal_vm_guest_KealBootstrap_nativePrivateBinderStatus' in symbols['libguestboot.so']
  assert 'Java_dev_' not in symbols['libkeal_vm.so']+symbols['libguestboot.so']
  original={'libguestlinker.so':'system/bin/bootstrap/linker64','libguestapp_process.so':'system/bin/app_process64','libguesthealthservice.so':'vendor/bin/hw/android.hardware.health-service.example','libguestpowerservice.so':'vendor/bin/hw/android.hardware.power-service.example','libguestinstalld.so':'system/bin/installd','libguestsurfaceflinger.so':'system/bin/surfaceflinger','libguestbootanimation.so':'system/bin/bootanimation',**{x:'apex/com.android.art/lib64/'+x for x in ['libc++.so','libnativehelper.so','libsigchain.so']}}
  for name,rel in original.items():assert digest(n/name)==digest(R/'redroid15/fullroot'/rel),name
  result.update(ELF_dependencies=deps,JNI_host_methods_matched=len(methods),JNI_guest_bootstrap_matched=True,unchanged_original_guest_ELFs=len(original))
  # Check the actual APEX archive, not only external metadata. Stream hash every
  # member and verify its catalog, current bootstrap JAR and contained DEX.
  props=dict(x.split('=',1) for x in (assets/'apex-runtime.properties').read_text().splitlines() if '=' in x)
  catalog_name='system/etc/keal_vm-apex/catalog-'+props['catalog.sha256']+'.json';bootstrap_name='system/framework/keal_vm-bootstrap-'+props['bootstrap.sha256']+'.jar'
  records={};catalog_bytes=None;jar_bytes=None;total=0
  with tarfile.open(assets/'apex-supplement.tar.gz','r|gz') as tar:
   for m in tar:
    assert m.isfile() and m.name not in records and not m.name.startswith('/') and '..' not in Path(m.name).parts
    with tar.extractfile(m) as f:
     if m.name in (catalog_name,bootstrap_name):
      assert m.size<8*1024*1024;data=f.read();sha=hashlib.sha256(data).hexdigest()
      if m.name==catalog_name:catalog_bytes=data
      else:jar_bytes=data
     else:sha=hashlib.file_digest(f,'sha256').hexdigest()
    records[m.name]=(m.size,sha);total+=m.size
  assert total==int(props['unpacked.bytes']);assert catalog_bytes is not None and jar_bytes is not None
  assert hashlib.sha256(catalog_bytes).hexdigest()==props['catalog.sha256'];assert hashlib.sha256(jar_bytes).hexdigest()==props['bootstrap.sha256']
  catalog=json.loads(catalog_bytes);assert catalog['bootstrapPath']==bootstrap_name and catalog['bootstrapSha256']==props['bootstrap.sha256']
  assert catalog['baseArchiveSha256']==hashes['boot-rootfs.tar.gz'];assert len(catalog['modules'])==int(props['modules'])
  inventory={x['path']:(x['bytes'],x['sha256']) for x in catalog['files']};assert len(inventory)==len(catalog['files'])==int(props['files.required'])
  assert len(records)-1==int(props['files.added'])
  for rel,identity in records.items():
   if rel!=catalog_name:assert inventory[rel]==identity,rel
  assert jar_bytes==(R/'build-manual/keal_vm-bootstrap-apex-v1.jar').read_bytes()
  with zipfile.ZipFile(io.BytesIO(jar_bytes)) as z:
   assert z.namelist()==['classes.dex'];dex=z.read('classes.dex');assert dex==(R/'build-manual/guest-dex/classes.dex').read_bytes()
  (w/'bootstrap.dex').write_bytes(dex);(w/'apex-catalog.json').write_bytes(catalog_bytes)
  text=run('bootstrap-dex-header',[bt/'dexdump','-f',w/'bootstrap.dex'])
  assert "'Lkeal/vm/guest/KealBootstrap;'" in text
  result.update(APEX_catalog_verified=True,APEX_added_files=len(records)-1,APEX_modules=len(catalog['modules']),bootstrap_sha256=props['bootstrap.sha256'],bootstrap_new_package_verified=True)
  rust_exports={'libkeal_vm.so':['keal_vm_decode_boot_archive','keal_vm_display_dimensions','keal_vm_copy_rgba_rows','keal_vm_publish_noreplace_rust'],
                'libguestboot.so':['keal_vm_normalize_path','keal_vm_display_dimensions','keal_vm_installd_owner_permitted']}
  for module,names in rust_exports.items():
   for symbol in names:assert ' T '+symbol+'\n' in symbols[module],symbol
  result.update(rust_core_exports=rust_exports,success=True)
  print(json.dumps(result,indent=2))
 except BaseException as e:
  result.update(error=repr(e));raise
 finally:(w/'result.json').write_text(json.dumps(result,indent=2))
 return 0
if __name__=='__main__':raise SystemExit(main())
