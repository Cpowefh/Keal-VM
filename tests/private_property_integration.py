#!/usr/bin/env python3
"""Real original-Bionic shared-property and failure-path checks, exact supplied APK modules."""
from pathlib import Path
import argparse,errno,hashlib,json,os,secrets,shutil,signal,subprocess,time,zipfile
p=argparse.ArgumentParser();p.add_argument('--native-dir',type=Path,required=True);p.add_argument('--guest-root',type=Path,required=True);p.add_argument('--work-dir',type=Path,required=True);p.add_argument('--apk',type=Path);a=p.parse_args()
r=Path(__file__).resolve().parents[1];source=a.native_dir.resolve();image=a.guest_root.resolve();d=a.work_dir.resolve();d.mkdir(parents=True,exist_ok=True);n=d/'native';n.mkdir(exist_ok=True)
def digest(file):
 with file.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
children=[];result={'full_Android_boot_verified':False,'installed_app_device_retest_performed':False,'environment':'ordinary native Termux UID; original pinned guest Bionic APIs; not installed Keal-VM UID'}
def launch(tag,args,e):
 with (d/(tag+'.stdout')).open('wb') as out,(d/(tag+'.stderr')).open('wb') as err:child=subprocess.Popen(list(map(str,args)),env=e,stdout=out,stderr=err,start_new_session=True)
 children.append(child);return child
def stop(child):
 if child.poll() is None:os.killpg(child.pid,signal.SIGKILL);child.wait(timeout=10)
def marker(child,tag,text,seconds=10):
 end=time.monotonic()+seconds
 while time.monotonic()<end:
  if text in (d/(tag+'.stdout')).read_text(errors='replace'):return
  if child.poll() is not None:raise RuntimeError(f'{tag} exited {child.returncode} before {text}')
  time.sleep(.02)
 raise RuntimeError(tag+' readiness deadline')
try:
 for file in source.glob('*.so'):shutil.copyfile(file,n/file.name);(n/file.name).chmod(0o700)
 if a.apk:
  with zipfile.ZipFile(a.apk) as z:
   for name in ['libguestboot.so','libguestbinderbroker.so']:assert hashlib.sha256(z.read('lib/arm64-v8a/'+name)).hexdigest()==digest(n/name),name+' not the supplied APK module'
  result['apk_sha256']=digest(a.apk);result['exact_signed_APK_modules_verified']=True
 ndk=r/'.toolchain/android-sdk/ndk/30.0.15729638/toolchains/llvm/prebuilt/linux-arm64'
 with (d/'probe-compile.log').open('wb') as log:subprocess.run([str(ndk/'bin/aarch64-linux-android35-clang'),'-std=c11','-D_GNU_SOURCE','-O2','-Wall','-Wextra',str(r/'tests/private_property_rpc.c'),'-ldl','-o',str(n/'libprivatepropertyrpc.so')],stdout=log,stderr=subprocess.STDOUT,check=True)
 # A managed property-only fixture avoids altering the full-system or installed-App data.
 root=d/'property-root'
 if root.exists():shutil.rmtree(root)
 (root/'system/etc').mkdir(parents=True);(root/'data').mkdir()
 manifest=image/'system/etc/keal_vm-properties.files';shutil.copyfile(manifest,root/'system/etc/keal_vm-properties.files')
 for relative in manifest.read_text().splitlines():
  relative=relative.strip()
  if not relative or relative.startswith('#'):continue
  assert not relative.startswith('/') and '..' not in Path(relative).parts
  dest=root/relative;dest.parent.mkdir(parents=True,exist_ok=True);shutil.copyfile(image/relative,dest)
 libs=[str(n)]+[str(image/x.lstrip('/')) for x in (image/'system/etc/keal_vm-boot-libraries.list').read_text().splitlines() if x and not x.startswith('#')]
 aliases=list(dict.fromkeys(['keal_vm_guest','system','com_android_runtime','com_android_art','com_android_i18n','com_android_conscrypt']+[x.name.replace('.','_') for x in (image/'apex').iterdir() if x.name.startswith('com.')]))
 allowed=':'.join(map(str,[image,n,d]));lines=[f'dir.keal_vm = {n}','[keal_vm]','additional.namespaces = '+','.join(aliases),'namespace.default.isolated = true','namespace.default.visible = true','namespace.default.search.paths = '+':'.join(libs),'namespace.default.permitted.paths = '+allowed]
 for alias in aliases:lines += [f'namespace.{alias}.isolated = true',f'namespace.{alias}.visible = true',f'namespace.{alias}.permitted.paths = '+allowed,f'namespace.{alias}.links = default',f'namespace.{alias}.link.default.allow_all_shared_libs = true']
 cfg=d/'ld.config.txt';cfg.write_text('\n'.join(lines)+'\n')
 base={'PATH':'/system/bin','TZ':'UTC','LANG':'en_US.UTF-8','LD_CONFIG_FILE':str(cfg),'LD_LIBRARY_PATH':':'.join(libs),'KEAL_VM_GUEST_ROOT':str(root),'KEAL_VM_GUEST_ROOT_REAL':str(root),'KEAL_VM_NATIVE_DIR':str(n),'KEAL_VM_NATIVE_DIR_REAL':str(n),'KEAL_VM_BOOT_LOG_DIR':str(d)}
 def broker_env():return dict(base,KEAL_VM_BINDER_SOCKET='keal_vm.properties.'+str(os.getpid())+'.'+secrets.token_hex(6),KEAL_VM_BINDER_TOKEN=secrets.token_hex(16),KEAL_VM_PROPERTY_FILE=str(d/('properties-'+str(time.time_ns())+'.area')))
 def session(index):
  e=broker_env();b=launch('broker'+str(index),[n/'libguestlinker.so',n/'libguestbinderbroker.so'],e);end=time.monotonic()+6
  while time.monotonic()<end:
   if 'PRIVATE_BINDER_BROKER_READY' in (d/('broker'+str(index)+'.stderr')).read_text(errors='replace'):break
   if b.poll() is not None:raise RuntimeError('broker start failed '+str(b.returncode))
   time.sleep(.02)
  else:raise RuntimeError('broker startup deadline')
  e['LD_PRELOAD']=str(n/'libguestdiag.so')+':'+str(n/'libguestboot.so');return b,e
 def run(tag,mode,e,*args):
  child=launch(tag,[n/'libguestlinker.so',n/'libprivatepropertyrpc.so',mode,*args],e);assert child.wait(timeout=25)==0,tag+' failed';return (d/(tag+'.stdout')).read_text()
 broker,e=session(1)
 assert 'POLICY_AND_ORIGINAL_SDK_OK' in run('policy','policy',e);result['readonly_reserved_control_UTF8_policy_and_original_bionic_sdk']=True
 watch=launch('watch',[n/'libguestlinker.so',n/'libprivatepropertyrpc.so','watch'],e);marker(watch,'watch','PRIVATE_PROPERTY_WATCH_READY');run('write','write',e);assert watch.wait(timeout=8)==0;result['cross_process_original_cached_handle_and_futex_wake']=True
 readers=[launch('stress'+str(i),[n/'libguestlinker.so',n/'libprivatepropertyrpc.so','stress-reader'],e) for i in range(3)]
 for i,child in enumerate(readers):marker(child,'stress'+str(i),'PRIVATE_PROPERTY_STRESS_READER_READY')
 run('stress-writer','stress-writer',e)
 for child in readers:assert child.wait(timeout=15)==0
 result['original_bionic_300000_untorn_reads_and_600_shared_writes']=True
 run('timeout','timeout',e);run('readonly','readonly',e);result['real_futex_timeout_and_kernel_readonly_mapping']=True
 bad=launch('wrong-token',[n/'libguestlinker.so',n/'libprivatepropertyrpc.so','timeout'],dict(e,KEAL_VM_BINDER_TOKEN='0'*32));assert bad.wait(timeout=8)==121;result['authentication_failure_no_host_fallback']=True
 link=d/('area-link-'+str(time.time_ns()));link.symlink_to(e['KEAL_VM_PROPERTY_FILE']);bad=launch('symlink',[n/'libguestlinker.so',n/'libprivatepropertyrpc.so','timeout'],dict(e,KEAL_VM_PROPERTY_FILE=str(link)));assert bad.wait(timeout=8)==121;result['symlink_mapping_rejected']=True
 second=launch('second-writer',[n/'libguestlinker.so',n/'libguestbinderbroker.so'],broker_env());assert second.wait(timeout=8)==5;assert 'errno='+str(errno.EBUSY) in (d/'second-writer.stderr').read_text(errors='replace'),'second writer failed for an unexpected reason';result['kernel_exclusive_writer_lock']=True
 watch=launch('globalwatch',[n/'libguestlinker.so',n/'libprivatepropertyrpc.so','watch-global'],e);marker(watch,'globalwatch','PRIVATE_PROPERTY_GLOBAL_WATCH_READY');run('create','create',e);assert watch.wait(timeout=8)==0;result['new_key_publication_and_global_futex_wake']=True
 token='v11-'+secrets.token_hex(6);run('persistent-write','persist-write',e,token)
 propdir=root/'data/property';propdir.chmod(0o500)
 try:run('persistent-io-failure','persist-fail',e,token)
 finally:propdir.chmod(0o700)
 result['actual_persistence_io_failure_not_acknowledged_or_published']=True
 death=launch('death',[n/'libguestlinker.so',n/'libprivatepropertyrpc.so','death'],e);marker(death,'death','PRIVATE_PROPERTY_BACKEND_DEATH_READY');stop(broker);assert death.wait(timeout=8)==0;result['backend_death_is_not_success']=True
 broker,e=session(2);run('persistent-read','persist-read',e,token);result['durable_restart_persistence_and_volatile_session_reset']=True;stop(broker)
 saved=propdir/'keal_vm-persistent-v1.bin';raw=saved.read_bytes();corrupt=bytearray(raw);corrupt[-2]^=1;saved.write_bytes(corrupt)
 try:
  corrupt_broker=launch('corrupt-persistence',[n/'libguestlinker.so',n/'libguestbinderbroker.so'],broker_env());assert corrupt_broker.wait(timeout=8)==5;assert 'errno='+str(errno.EBADMSG) in (d/'corrupt-persistence.stderr').read_text(errors='replace'),'corrupt journal did not produce EBADMSG';result['corrupt_persistence_fails_closed_without_resetting_user_values']=True
 finally:saved.write_bytes(raw)
 result['returncode']=0
except Exception as error:result.update(returncode=1,error=repr(error))
finally:
 for child in reversed(children):stop(child)
(d/'result.json').write_text(json.dumps(result,indent=2));print(json.dumps(result,indent=2),flush=True);raise SystemExit(result['returncode'])
