#!/usr/bin/env python3
"""Preloaded ashmem API and original guest SharedMemory JNI with SCM_RIGHTS."""
from pathlib import Path
import argparse,hashlib,json,os,secrets,shutil,signal,subprocess,time,zipfile
p=argparse.ArgumentParser();p.add_argument('--native-dir',type=Path,required=True);p.add_argument('--guest-root',type=Path,required=True);p.add_argument('--work-dir',type=Path,required=True);p.add_argument('--apk',type=Path);a=p.parse_args()
r=Path(__file__).resolve().parents[1];d=a.work_dir.resolve();d.mkdir(parents=True,exist_ok=True);root=a.guest_root.resolve();n=d/'native';n.mkdir(exist_ok=True);result={'full_Android_boot_verified':False,'installed_app_device_retest_performed':False,'scope':'real guest ELF/JNI and file-backed ashmem compatibility under actual ordinary Termux UID, not installed App UID'};children=[]
def digest(p):
 with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def launch(tag,args,e):
 with (d/(tag+'.stdout')).open('wb') as out,(d/(tag+'.stderr')).open('wb') as err:child=subprocess.Popen(list(map(str,args)),env=e,stdout=out,stderr=err,start_new_session=True)
 children.append(child);return child
def stop(child):
 if child.poll() is None:os.killpg(child.pid,signal.SIGKILL);child.wait(timeout=10)
try:
 for file in a.native_dir.resolve().glob('*.so'):shutil.copyfile(file,n/file.name);(n/file.name).chmod(0o700)
 if a.apk:
  with zipfile.ZipFile(a.apk) as z:
   for name in ('libguestboot.so','libguestbinderbroker.so'):assert hashlib.sha256(z.read('lib/arm64-v8a/'+name)).hexdigest()==digest(n/name)
  result['apk_sha256']=digest(a.apk);result['exact_signed_APK_modules_verified']=True
 cc=r/'.toolchain/android-sdk/ndk/30.0.15729638/toolchains/llvm/prebuilt/linux-arm64/bin/aarch64-linux-android35-clang'
 with (d/'native-compile.log').open('wb') as log:subprocess.run(list(map(str,[cc,'-std=c11','-D_GNU_SOURCE','-O2','-Wall','-Wextra',r/'tests/real_shared_memory_native.c','-ldl','-o',n/'librealsharedmemoryprobe.so'])),stdout=log,stderr=subprocess.STDOUT,check=True)
 classes=d/'classes';classes.mkdir(exist_ok=True);dex=d/'dex';dex.mkdir(exist_ok=True);sdk=r/'.toolchain/android-sdk';jar=sdk/'platforms/android-35/android.jar'
 with (d/'java-compile.log').open('wb') as log:
  subprocess.run(list(map(str,['javac','-source','8','-target','8','-classpath',jar,'-d',classes,r/'tests/RealSharedMemoryProbe.java'])),stdout=log,stderr=subprocess.STDOUT,check=True)
  subprocess.run(list(map(str,['java','-cp',sdk/'build-tools/35.0.0/lib/d8.jar','com.android.tools.r8.D8','--lib',jar,'--min-api','29','--output',dex,classes/'RealSharedMemoryProbe.class'])),stdout=log,stderr=subprocess.STDOUT,check=True)
 probe=d/'RealSharedMemoryProbe.dex'
 if probe.exists():probe.unlink()
 shutil.copyfile(dex/'classes.dex',probe);probe.chmod(0o444)
 libs=[str(n)]+[str(root/x.lstrip('/')) for x in (root/'system/etc/keal_vm-boot-libraries.list').read_text().splitlines() if x and not x.startswith('#')]
 aliases=list(dict.fromkeys(['keal_vm_guest','system','com_android_runtime','com_android_art','com_android_i18n','com_android_conscrypt']+[x.name.replace('.','_') for x in (root/'apex').iterdir() if x.name.startswith('com.')]))
 permitted=':'.join(map(str,[root,n,d]));lines=[f'dir.keal_vm = {n}','[keal_vm]','additional.namespaces = '+','.join(aliases),'namespace.default.isolated = true','namespace.default.visible = true','namespace.default.search.paths = '+':'.join(libs),'namespace.default.permitted.paths = '+permitted]
 for alias in aliases:lines += [f'namespace.{alias}.isolated = true',f'namespace.{alias}.visible = true',f'namespace.{alias}.permitted.paths = '+permitted,f'namespace.{alias}.links = default',f'namespace.{alias}.link.default.allow_all_shared_libs = true']
 cfg=d/'ld.config.txt';cfg.write_text('\n'.join(lines)+'\n')
 e={'PATH':'/system/bin','TZ':'UTC','LANG':'en_US.UTF-8','LD_CONFIG_FILE':str(cfg),'LD_LIBRARY_PATH':':'.join(libs),'KEAL_VM_GUEST_ROOT':str(root),'KEAL_VM_GUEST_ROOT_REAL':str(root),'KEAL_VM_NATIVE_DIR':str(n),'KEAL_VM_NATIVE_DIR_REAL':str(n),'KEAL_VM_BOOT_LOG_DIR':str(d),'KEAL_VM_BINDER_SOCKET':'keal_vm.shm.'+secrets.token_hex(8),'KEAL_VM_BINDER_TOKEN':secrets.token_hex(16),'KEAL_VM_PROPERTY_FILE':str(d/('private-properties-'+str(time.time_ns())+'.area'))}
 for key,path in [('ANDROID_ROOT','system'),('ANDROID_ART_ROOT','apex/com.android.art'),('ANDROID_RUNTIME_ROOT','apex/com.android.runtime'),('ANDROID_I18N_ROOT','apex/com.android.i18n'),('ANDROID_TZDATA_ROOT','apex/com.android.tzdata'),('ANDROID_DATA','data')]:e[key]=str(root/path)
 broker=launch('broker',[n/'libguestlinker.so',n/'libguestbinderbroker.so'],e);deadline=time.monotonic()+6
 while time.monotonic()<deadline:
  if 'PRIVATE_BINDER_BROKER_READY' in (d/'broker.stderr').read_text(errors='replace'):break
  if broker.poll() is not None:raise RuntimeError('broker died before readiness')
  time.sleep(.02)
 else:raise RuntimeError('broker startup deadline')
 e['LD_PRELOAD']=str(n/'libguestdiag.so')+':'+str(n/'libguestboot.so')
 native=launch('native',[n/'libguestlinker.so',n/'librealsharedmemoryprobe.so'],e);assert native.wait(timeout=20)==0,'original guest/kernel memory test failed'
 raw=(d/'native.stdout').read_text(errors='replace');err=(d/'native.stderr').read_text(errors='replace');assert 'REAL_FILE_BACKEND_SHARED_DATA_RO_AND_EXEC_DOWNGRADE_OK' in raw and 'REAL_FILE_ASHMEM_SCM_RIGHTS_CHILD_OK' in raw
 assert 'GUEST_ASHMEM_FILE_BACKEND_ACTIVE' in err;result['preloaded_ashmem_api_file_backend_size_ioctls_and_cloexec']=True;result['cross_process_SCM_RIGHTS_shared_bytes']=True;result['cooperative_mmap_mprotect_exec_downgrade_and_protection_mask_contract']=True
 physical=':'.join(str(root/x.lstrip('/')) for x in (root/'system/etc/keal_vm-bootclasspath.list').read_text().splitlines() if x and not x.startswith('#'));logical=':'.join(x.strip() for x in (root/'system/etc/keal_vm-bootclasspath.list').read_text().splitlines() if x and not x.startswith('#'))
 e['BOOTCLASSPATH']=physical;e['CLASSPATH']=str(probe)
 xml=d/'available.xml'
 xml.write_bytes(b'<?xml version="1.0"?><config><setting name="sample" /></config>')
 java=launch('framework',[n/'libguestlinker.so',n/'libguestapp_process.so','-Xint','-Xusejit:false','-Xnoimage-dex2oat','-Ximage:'+str(root/'data/keal_vm-no-image.art'),'-Xbootclasspath-locations:'+logical,str(root/'system/bin'),'RealSharedMemoryProbe',xml],e)
 assert java.wait(timeout=35)==0,'real framework SharedMemory test failed';out=(d/'framework.stdout').read_text(errors='replace');err=(d/'framework.stderr').read_text(errors='replace')
 assert 'REAL_FRAMEWORK_SHARED_MEMORY_CREATE_MAP_GLOBAL_RO_AND_EXISTING_MAPPING_OK' in out and 'BOOT_ANDROID_RUNTIME_REGISTRATION_RESULT=0' in err and 'sdk=35 build_sdk=35' in err
 assert 'REAL_FILEINPUTSTREAM_AVAILABLE_AND_XML_OK' in out,'guest FileInputStream/XML check absent'
 result['original_ART_framework_and_SharedMemory_JNI_create_map_protection_verified']=True
 result['guest_ART_file_input_available_and_XML_parsing']=True
 result['returncode']=0
except Exception as error:result.update(returncode=1,error=repr(error))
finally:
 for child in reversed(children):stop(child)
(d/'result.json').write_text(json.dumps(result,indent=2));print(json.dumps(result,indent=2),flush=True);raise SystemExit(result['returncode'])
