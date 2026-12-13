#!/usr/bin/env python3
"""Exercise the shipped ApexInstaller on original guest ART and framework classes."""
from pathlib import Path
import argparse,hashlib,json,os,secrets,shutil,signal,subprocess,sys,tarfile,time,zipfile
p=argparse.ArgumentParser();p.add_argument('--apk',type=Path,required=True);p.add_argument('--native-dir',type=Path,required=True);p.add_argument('--guest-root',type=Path,required=True);p.add_argument('--work-dir',type=Path,required=True);p.add_argument('--compiled-classes-dir',type=Path,required=True);a=p.parse_args()
r=Path(__file__).resolve().parents[1];sdk=r/'.toolchain/android-sdk';ndk=sdk/'ndk/30.0.15729638/toolchains/llvm/prebuilt/linux-arm64';bt=sdk/'build-tools/35.0.0';root=a.guest_root.resolve();d=a.work_dir.resolve();native=d/'native';cache=d/'cache';children=[];result={'full_Android_boot_verified':False,'installed_app_device_retest_performed':False,'scope':'shipped installer on pinned original guest ART under actual Termux UID; not installed host App UID'}
def digest(path):
 with path.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def launch(name,argv,env):
 child=subprocess.Popen(list(map(str,argv)),cwd=r,env=env,stdout=(d/(name+'.stdout')).open('wb'),stderr=(d/(name+'.stderr')).open('wb'),start_new_session=True);children.append(child);return child
try:
 apk=a.apk.resolve();assert apk.is_file() and root.is_dir();d.mkdir(parents=True,exist_ok=True);native.mkdir(exist_ok=True);cache.mkdir(exist_ok=True)
 with zipfile.ZipFile(apk) as z:
  assert z.testzip() is None
  names=set(z.namelist());assert {'assets/boot-rootfs.tar.gz','assets/boot-runtime.properties','assets/apex-supplement.tar.gz','assets/apex-runtime.properties'}<=names
  supplement=d/'apex-supplement.tar.gz'
  with z.open('assets/apex-supplement.tar.gz') as source,supplement.open('wb') as target:shutil.copyfileobj(source,target,1024*1024)
  prop=z.read('assets/apex-runtime.properties').decode();props=dict(x.split('=',1) for x in prop.splitlines() if '=' in x);assert digest(supplement)==props['archive.sha256']
  assert z.read('assets/boot-runtime.properties')==(r/'host-app/src/main/assets/boot-runtime.properties').read_bytes(),'Pinned base metadata mismatch'
  catalog=None
  with tarfile.open(fileobj=z.open('assets/apex-supplement.tar.gz'),mode='r|gz') as tar:
   for item in tar:
    if item.name=='system/etc/keal_vm-apex/catalog-'+props['catalog.sha256']+'.json':
     with tar.extractfile(item) as source:catalog=json.load(source);break
  assert catalog and hashlib.sha256((json.dumps(catalog,ensure_ascii=False,separators=(',',':'))+'\n').encode()).hexdigest()==props['catalog.sha256']
  base=a.work_dir/'base-members.txt';base_names=set()
  with tarfile.open(r/'host-app/src/main/assets/boot-rootfs.tar.gz','r|gz') as tar:
   for item in tar:base_names.add(item.name)
  candidates=sorted(x['path'] for x in catalog['files'] if x['path'] not in base_names and x['path'].startswith(('apex/','system/apex/','system/system_ext/apex/','system/product/apex/','vendor/apex/','odm/apex/')))
  assert candidates,'no additive original APEX payload exists';planted=candidates[0]
  for member in sorted(x for x in names if x.startswith('lib/arm64-v8a/') and x.endswith('.so')):
   key=Path(member).name;target=native/key;target.write_bytes(z.read(member));target.chmod(0o700)
 # The APK lives under the private diagnostics/log allowlist so our explicitly
 # instrumented guest path adapter won't redirect the harness's host APK read.
 local_apk=d/'signed-production-input.apk';shutil.copyfile(apk,local_apk)
 assert digest(local_apk)==digest(apk),'test fixture APK copy SHA-256 mismatch'
 app_classes=d/'production-classes.dex'
 with zipfile.ZipFile(local_apk) as packaged:
  with packaged.open('classes.dex') as source,app_classes.open('wb') as target:shutil.copyfileobj(source,target,1024*1024)
 app_classes.chmod(0o444)
 classes=d/'classes';classes.mkdir(exist_ok=True);dex=d/'dex';dex.mkdir(exist_ok=True)
 compile_log=(d/'compile.log').open('wb')
 try:
  java_cp=str(sdk/'platforms/android-35/android.jar')+':'+str(a.compiled_classes_dir.resolve())
  subprocess.run(['javac','-source','8','-target','8','-classpath',java_cp,'-d',str(classes),str(r/'tests/ApexInstallerProbe.java')],stdout=compile_log,stderr=subprocess.STDOUT,check=True)
  subprocess.run(['java','-cp',str(bt/'lib/d8.jar'),'com.android.tools.r8.D8','--lib',str(sdk/'platforms/android-35/android.jar'),'--min-api','29','--output',str(dex),*[str(x) for x in sorted(classes.rglob('*.class'))]],stdout=compile_log,stderr=subprocess.STDOUT,check=True)
 finally:compile_log.close()
 probe=d/'ApexInstallerProbe.dex';shutil.copyfile(dex/'classes.dex',probe);probe.chmod(0o444)
 cc=r/'tools/termux_ndk_cc.py';wrapper=r/'tests/apex_installer_unpack_jni.c'
 rust_host=d/'rust/libkeal_vm_native_host.a'
 subprocess.run(['bash',str(r/'scripts/build_rust_native.sh'),'host',str(rust_host)],cwd=r,check=True)
 with (d/'native-compile.log').open('wb') as log:
  subprocess.run([sys.executable,cc,'-std=c11','-D_GNU_SOURCE','-O2',str(r/'tests/boot_unpack_cli.c'),str(r/'host-app/src/main/cpp/vm_boot_unpack.c'),str(rust_host),'-Wl,--gc-sections',str(ndk/'sysroot/usr/lib/aarch64-linux-android/libz.a'),'-o',str(native/'apex-unpack-cli')],cwd=r,check=True,stdout=log,stderr=subprocess.STDOUT)
 (native/'apex-unpack-cli').chmod(0o700)
 with (d/'native-publish-compile.log').open('wb') as log:
  subprocess.run([sys.executable,cc,'-std=c11','-D_GNU_SOURCE','-O2','-I'+str(ndk/'sysroot/usr/include'),str(r/'tests/apex_publish_cli.c'),str(r/'host-app/src/main/cpp/vm_atomic_publish.c'),str(rust_host),'-Wl,--gc-sections','-o',str(native/'apex-publish-cli')],cwd=r,check=True,stdout=log,stderr=subprocess.STDOUT)
 (native/'apex-publish-cli').chmod(0o700)
 # Verify the exact production helper preserves existing targets and moves only
 # into an absent target before using it on the additive guest files.
 publish_source=d/'publish-preflight-source';publish_target=d/'publish-preflight-target'
 publish_source.write_bytes(b'publisher-source');publish_target.write_bytes(b'caller-owned-sentinel')
 def published_errno(source,target):
  builder=subprocess.run([str(native/'apex-publish-cli'),str(source),str(target)],capture_output=True,text=True,check=True)
  import re
  match=re.search(r'errno=([0-9]+)',builder.stdout);assert match,builder.stdout
  return int(match.group(1))
 assert published_errno(publish_source,publish_target)==17
 assert publish_source.read_bytes()==b'publisher-source' and publish_target.read_bytes()==b'caller-owned-sentinel'
 publish_target.unlink();assert published_errno(publish_source,publish_target)==0
 assert publish_target.read_bytes()==b'publisher-source' and not publish_source.exists()
 result['production_renameat2_noreplace_absent_and_collision_sentinel_tests']=True
 libs=[str(native)]+[str(root/x.lstrip('/')) for x in (root/'system/etc/keal_vm-boot-libraries.list').read_text().splitlines() if x and not x.startswith('#')]
 aliases=list(dict.fromkeys(['keal_vm_guest','system','com_android_runtime','com_android_art','com_android_i18n','com_android_conscrypt']+[x.name.replace('.','_') for x in (root/'apex').iterdir() if x.name.startswith('com.')]))
 config=d/'ld.config.txt';permitted=':'.join(map(str,[root,native,d]));lines=[f'dir.keal_vm = {native}','[keal_vm]','additional.namespaces = '+','.join(aliases),'namespace.default.isolated = true','namespace.default.visible = true','namespace.default.search.paths = '+':'.join(libs),'namespace.default.permitted.paths = '+permitted]
 for alias in aliases:lines += [f'namespace.{alias}.isolated = true',f'namespace.{alias}.visible = true',f'namespace.{alias}.permitted.paths = '+permitted,f'namespace.{alias}.links = default',f'namespace.{alias}.link.default.allow_all_shared_libs = true']
 config.write_text('\n'.join(lines)+'\n')
 # The real production Java installer stages beside root, not inside it.
 # Keep both the relocated managed root's sibling staging and probe files
 # within the explicit developer physical-path allowlist (never '/' or /data).
 capture_allowlist=Path(os.path.commonpath([str(root.parent),str(d)]))
 assert capture_allowlist.is_relative_to(r/'diagnostics'),'unsafe developer staging allowlist'
 result['developer_installer_physical_allowlist']=str(capture_allowlist)
 env={'PATH':'/system/bin','TZ':'UTC','LANG':'en_US.UTF-8','LD_CONFIG_FILE':str(config),'LD_LIBRARY_PATH':':'.join(libs),'KEAL_VM_GUEST_ROOT':str(root),'KEAL_VM_GUEST_ROOT_REAL':str(root),'KEAL_VM_NATIVE_DIR':str(native),'KEAL_VM_NATIVE_DIR_REAL':str(native),'KEAL_VM_BOOT_LOG_DIR':str(capture_allowlist),'KEAL_VM_BINDER_SOCKET':'keal_vm.apex.'+secrets.token_hex(8),'KEAL_VM_BINDER_TOKEN':secrets.token_hex(16),'KEAL_VM_PROPERTY_FILE':str(d/('property-'+str(time.time_ns())+'.area')),'ANDROID_ROOT':str(root/'system'),'ANDROID_ART_ROOT':str(root/'apex/com.android.art'),'ANDROID_RUNTIME_ROOT':str(root/'apex/com.android.runtime'),'ANDROID_I18N_ROOT':str(root/'apex/com.android.i18n'),'ANDROID_TZDATA_ROOT':str(root/'apex/com.android.tzdata'),'ANDROID_DATA':str(root/'data')}
 broker=launch('broker',[native/'libguestlinker.so',native/'libguestbinderbroker.so'],env);end=time.monotonic()+6
 while time.monotonic()<end:
  if 'PRIVATE_BINDER_BROKER_READY' in (d/'broker.stderr').read_text(errors='replace'):break
  if broker.poll() is not None:raise RuntimeError('private broker exited before readiness')
  time.sleep(.02)
 else:raise TimeoutError('private broker readiness')
 env['APEX_ROOT']=str(root/'apex')
 env['LD_PRELOAD']=str(native/'libguestdiag.so')+':'+str(native/'libguestboot.so');env['CLASSPATH']=str(app_classes)+':'+str(probe)
 logical=':'.join(x.strip() for x in (root/'system/etc/keal_vm-bootclasspath.list').read_text().splitlines() if x and not x.startswith('#'));env['BOOTCLASSPATH']=':'.join(str(root/x.lstrip('/')) for x in logical.split(':'))
 linker=native/'libguestlinker.so';binary=native/'libguestapp_process.so';argv=[linker,binary,'-Xint','-Xusejit:false','-Xnoimage-dex2oat','-Ximage:'+str(root/'data/keal_vm-no-image.art'),'-Xbootclasspath-locations:'+logical,str(root/'system/bin'),'--nice-name=apex-installer-probe','keal.vm.ApexInstallerProbe',str(root),str(cache),str(local_apk),str(native),planted]
 probe_child=launch('installer-probe',argv,env)
 try:status=probe_child.wait(timeout=120)
 except subprocess.TimeoutExpired:
  try:os.killpg(probe_child.pid,signal.SIGKILL)
  except ProcessLookupError:pass
  probe_child.wait(timeout=10)
  out=(d/'installer-probe.stdout').read_text(errors='replace');err=(d/'installer-probe.stderr').read_text(errors='replace')
  raise TimeoutError('guest ART installer probe exceeded 120s; stdout='+out[-2000:]+' stderr='+err[-3000:])
 out=(d/'installer-probe.stdout').read_text(errors='replace');err=(d/'installer-probe.stderr').read_text(errors='replace')
 assert status==0,'real guest ApexInstaller failed status='+str(status)+' stdout='+out[-2000:]+' stderr='+err[-3000:]
 assert 'GUEST_APPS_INSTALLER_ORIGINAL_HASHED_APKS_CONFLICT_REJECTION_AND_IDEMPOTENT_OK' in out
 assert 'APEX_CONTENT_ADDRESSED_UPGRADE_PRESERVES_OLD_BOOTSTRAP_CATALOG_AND_USER_DATA_OK' in out
 result['content_addressed_bootstrap_upgrade_preserves_old_files_and_user_data']=True
 result['exact_APK_original_guest_apps_additive_installer_conflict_and_idempotent']=True
 assert 'APEX_INSTALLER_ORIGINAL_GUEST_ART_HASHED_FACTORY_FILES_AND_ORIGINAL_CONTAINERS_OK' in out and 'APEX_INSTALLER_NO_OVERWRITE_REJECTION_AND_SENTINEL_PRESERVED_OK' in out and 'APEX_INSTALLER_FINAL_RECEIPT_AND_IDEMPOTENT_REENTRY_OK' in out
 result.update(returncode=0,production_signed_apk_sha256=digest(apk),apex_modules=len(catalog['modules']),apex_catalog_sha256=props['catalog.sha256'],original_guest_apex_installer_no_overwrite_and_idempotent_tests=True,guest_framework_binder_metadata_service_test_pending_full_boot=True)
except Exception as error:
 import traceback
 result.update(returncode=1,error=repr(error),traceback=traceback.format_exc())
finally:
 for child in reversed(children):
  if child.poll() is None:
   try:os.killpg(child.pid,signal.SIGKILL)
   except ProcessLookupError:pass
   try:child.wait(timeout=10)
   except subprocess.TimeoutExpired:pass
(d/'result.json').write_text(json.dumps(result,indent=2));print(json.dumps(result,indent=2),flush=True);raise SystemExit(result['returncode'])
