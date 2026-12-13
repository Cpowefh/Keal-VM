#!/usr/bin/env python3
"""Real private daemon + unchanged original C++ proxies and remote owner deaths.
Never installs/starts the host App, uses host Binder, or calls this Android boot.
"""
from pathlib import Path
import argparse,fcntl,hashlib,json,os,secrets,signal,subprocess,time,zipfile
p=argparse.ArgumentParser();p.add_argument('--apk',type=Path,required=True);p.add_argument('--guest-root',type=Path,required=True);p.add_argument('--work-dir',type=Path,required=True);p.add_argument('--dev-service',type=Path);p.add_argument('--dev-native-dir',type=Path);a=p.parse_args()
r=Path(__file__).resolve().parents[1];root=a.guest_root.resolve();work=a.work_dir.resolve();apk=a.apk.resolve()
lock=(root/'data/keal_vm-graphics-test.lock').open('a');fcntl.flock(lock,fcntl.LOCK_EX|fcntl.LOCK_NB)
work.mkdir(parents=True,exist_ok=False);native=work/'native';native.mkdir();children=[]
result={'started_epoch':time.time(),'full_Android_boot_verified':False,'installed_app_device_retest_performed':False,'scope':'ordinary Termux UID original C++ Binder proxy and no-kernel-suspend component'}
def sha(p):
 with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def launch(tag,elf,e,extra=()):
 with (work/(tag+'.stdout')).open('wb') as out,(work/(tag+'.stderr')).open('wb') as err:child=subprocess.Popen([str(native/'libguestlinker.so'),str(native/elf),*extra],env=e,stdout=out,stderr=err,start_new_session=True)
 children.append(child);return child
try:
 with zipfile.ZipFile(apk) as z:
  for name in z.namelist():
   if name.startswith('lib/arm64-v8a/') and name.endswith('.so'):
    dest=native/Path(name).name;dest.write_bytes(z.read(name));dest.chmod(0o700)
 if a.dev_native_dir:
  for elf in a.dev_native_dir.glob('*.so'):
   dest=native/elf.name;dest.write_bytes(elf.read_bytes());dest.chmod(0o700)
 if a.dev_service:
  service=native/'libguestsuspendservice.so';service.write_bytes(a.dev_service.read_bytes());service.chmod(0o700)
 result.update(apk_sha256=sha(apk),daemon_from_exact_APK=not bool(a.dev_service or a.dev_native_dir),daemon_sha256=sha(native/'libguestsuspendservice.so'))
 cc=r/'.toolchain/android-sdk/ndk/30.0.15729638/toolchains/llvm/prebuilt/linux-arm64/bin/aarch64-linux-android35-clang'
 with (work/'probe-compile.log').open('wb') as log:subprocess.run([cc,'-std=c11','-D_GNU_SOURCE','-O2','-Wall','-Wextra',r/'tests/guest_suspend_control_probe.c','-ldl','-lbinder_ndk','-o',native/'libsuspendprobe.so'],stdout=log,stderr=subprocess.STDOUT,check=True)
 with (work/'looper-compile.log').open('wb') as log:subprocess.run([cc,'-std=c11','-D_GNU_SOURCE','-O2','-Wall','-Wextra',r/'tests/guest_binder_looper_probe.c','-ldl','-lbinder_ndk','-o',native/'liblooperprobe.so'],stdout=log,stderr=subprocess.STDOUT,check=True)
 libs=[str(native)]+[str(root/x.lstrip('/')) for x in (root/'system/etc/keal_vm-boot-libraries.list').read_text().splitlines() if x and not x.startswith('#')]
 cfg=work/'ld.config.txt';aliases=['keal_vm_guest','system','com_android_art'];lines=['dir.probe = '+str(native),'[probe]','additional.namespaces = '+','.join(aliases),'namespace.default.isolated = true','namespace.default.visible = true','namespace.default.search.paths = '+':'.join(libs),'namespace.default.permitted.paths = '+':'.join(map(str,[root,native,work]))]
 for ns in aliases:lines += [f'namespace.{ns}.isolated = true',f'namespace.{ns}.visible = true',f'namespace.{ns}.search.paths = '+':'.join(libs),f'namespace.{ns}.permitted.paths = '+':'.join(map(str,[root,native,work])),f'namespace.{ns}.links = default',f'namespace.{ns}.link.default.allow_all_shared_libs = true']
 cfg.write_text('\n'.join(lines)+'\n');e={'PATH':'/system/bin','TZ':'UTC','LANG':'C.UTF-8','LD_CONFIG_FILE':str(cfg),'LD_LIBRARY_PATH':':'.join(libs),'LD_PRELOAD':str(native/'libguestdiag.so')+':'+str(native/'libguestboot.so'),'KEAL_VM_GUEST_ROOT':str(root),'KEAL_VM_GUEST_ROOT_REAL':str(root),'KEAL_VM_NATIVE_DIR':str(native),'KEAL_VM_NATIVE_DIR_REAL':str(native),'KEAL_VM_BOOT_LOG_DIR':str(work),'KEAL_VM_BINDER_SOCKET':'vm.suspend.'+secrets.token_hex(8),'KEAL_VM_BINDER_TOKEN':secrets.token_hex(16),'KEAL_VM_PROPERTY_FILE':str(work/'property.area'),'KEAL_VM_SUSPEND_CONTROL_PROFILE':'logical-no-kernel-v1'}
 b=dict(e);b.pop('LD_PRELOAD');broker=launch('broker','libguestbinderbroker.so',b);time.sleep(.3);assert broker.poll() is None
 pool=launch('looper-server','liblooperprobe.so',e,['server']);deadline=time.monotonic()+6
 while 'ORIGINAL_LOOPER_SERVER_READY' not in (work/'looper-server.stdout').read_text():
  assert pool.poll() is None;assert time.monotonic()<deadline;time.sleep(.01)
 blocked=[]
 for i in range(2):
  blocked.append(launch('looper-block-'+str(i),'liblooperprobe.so',e,['block']));deadline=time.monotonic()+6
  while 'ORIGINAL_LOOPER_BLOCKED count='+str(i+1) not in (work/'looper-server.stdout').read_text():
   assert pool.poll() is None;assert time.monotonic()<deadline,'missing real spawned looper';time.sleep(.01)
 release=launch('looper-release','liblooperprobe.so',e,['release']);assert release.wait(timeout=5)==0
 for child in blocked:assert child.wait(timeout=5)==0
 check=launch('looper-completed','liblooperprobe.so',e,['completed']);assert check.wait(timeout=5)==0
 result['original_Binder_threadpool_two_blocked_calls_third_release_verified']=True
 os.killpg(pool.pid,signal.SIGKILL);pool.wait(timeout=5)
 disabled=dict(e);disabled.pop('KEAL_VM_SUSPEND_CONTROL_PROFILE');off=launch('disabled','libguestsuspendservice.so',disabled);assert off.wait(timeout=5)==2
 server=launch('service','libguestsuspendservice.so',e);deadline=time.monotonic()+8
 while 'LOGICAL_SUSPEND_SERVICES_REGISTERED' not in (work/'service.stdout').read_text():
  assert server.poll() is None,'daemon failed';assert time.monotonic()<deadline,'registration timeout';time.sleep(.01)
 probe=launch('original-proxy','libsuspendprobe.so',e);assert probe.wait(timeout=30)==0,'original proxy failed'
 assert 'LOGICAL_SUSPEND_ORIGINAL_CPP_PROXY_OK' in (work/'original-proxy.stdout').read_text()
 def state(tag):
  child=launch(tag,'libsuspendprobe.so',e,['state']);assert child.wait(timeout=6)==0
  text=(work/(tag+'.stdout')).read_text();line=next(x for x in text.splitlines() if x.startswith('LOGICAL_SUSPEND_STATE '));return {k:v for k,v in (x.split('=',1) for x in line.split()[1:])}
 def await_empty(tag):
  for retry in range(30):
   s=state(tag+'-'+str(retry))
   if s['active']=='0' and s['cookies']=='0':return s
   time.sleep(.01)
  raise AssertionError('actual remote owner death failed to reclaim subscription/cookie: '+str(s))
 initial=await_empty('after-proxy')
 capacity=launch('capacity','libsuspendprobe.so',e,['capacity']);assert capacity.wait(timeout=20)==0
 capacity_log=(work/'capacity.stdout').read_text();assert 'LOGICAL_SUSPEND_CAPACITY_OK' in capacity_log and 'active=64 cookies=64' in capacity_log
 initial=await_empty('after-capacity')
 for i in range(16):
  worker=launch('owner-'+str(i),'libsuspendprobe.so',e,['hold']);deadline=time.monotonic()+6
  while 'LOGICAL_SUSPEND_CALLBACK_OWNER_READY' not in (work/('owner-'+str(i)+'.stdout')).read_text():
   assert worker.poll() is None;assert time.monotonic()<deadline;time.sleep(.01)
  live=state('live-'+str(i));assert live['active']=='1' and live['cookies']=='1'
  os.killpg(worker.pid,signal.SIGKILL);assert worker.wait(timeout=5)==-signal.SIGKILL
  last=await_empty('dead-'+str(i));assert int(last['deaths'])==int(initial['deaths'])+i+1
 # Also stop with a LIVE subscriber: daemon must unlink, not rely on owner death.
 owner=launch('shutdown-owner','libsuspendprobe.so',e,['hold']);deadline=time.monotonic()+6
 while 'LOGICAL_SUSPEND_CALLBACK_OWNER_READY' not in (work/'shutdown-owner.stdout').read_text():
  assert owner.poll() is None;assert time.monotonic()<deadline;time.sleep(.01)
 os.killpg(server.pid,signal.SIGTERM);assert server.wait(timeout=8)==0,'graceful service teardown failed'
 final=(work/'service.stdout').read_text();assert 'pending_cookies=0' in final and 'wakeups_emitted=0' in final and 'closing=1' in final
 brokerlog=(work/'broker.stderr').read_text();assert 'name=suspend_control ' in brokerlog and 'name=suspend_control_internal ' in brokerlog
 assert 'GUEST_DIAG_FATAL' not in (work/'service.stderr').read_text(errors='replace')
 result.update(returncode=0,original_CPP_proxy_contract_passed=True,real_owner_death_cleanup_cycles=16,live_subscriber_graceful_unlink_passed=True,bounded_subscription_capacity_and_recovery_verified=True,kernel_autosuspend_returned_false=True,forceSuspend_returned_false=True,kernel_statistics_explicitly_unsupported=True,no_stable_metadata_claim=True,no_fake_wakeup_events=True,initial_after_proxy=initial,last_after_death=last)
except Exception as ex:result.update(returncode=1,error=repr(ex))
finally:
 for child in reversed(children):
  if child.poll() is None:os.killpg(child.pid,signal.SIGKILL)
  child.wait(timeout=5)
result['finished_epoch']=time.time();(work/'result.json').write_text(json.dumps(result,indent=2));print(json.dumps(result,indent=2),flush=True);raise SystemExit(result['returncode'])
