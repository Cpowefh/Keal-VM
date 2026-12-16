#!/usr/bin/env python3
"""Original installd on an isolated development root; explicit single-UID profile."""
from pathlib import Path
import argparse,fcntl,hashlib,json,os,secrets,shutil,signal,subprocess,time,zipfile
p=argparse.ArgumentParser();p.add_argument("--native-dir",type=Path);p.add_argument("--apk",type=Path);p.add_argument("--work-dir",type=Path);p.add_argument("--single-uid",action="store_true");p.add_argument("--rpc",action="store_true");p.add_argument("--owner-boundaries",action="store_true");p.add_argument("--require-original-rpc-denial",action="store_true");p.add_argument("--source-root",type=Path,help="clone this developer image to a NEW --work-dir/root; never reuse its data");a=p.parse_args()
if a.require_original_rpc_denial and not a.rpc:p.error('--require-original-rpc-denial requires --rpc')
R=Path(__file__).resolve().parents[1];default=R/'diagnostics/review-20261212-v49-boot/installd-probe'
N=a.native_dir.resolve() if a.native_dir else R/'build-manual/lib/arm64-v8a'
D=a.work_dir.resolve() if a.work_dir else default
if a.source_root:
 if not a.work_dir:p.error('--source-root requires a fresh --work-dir')
 SOURCE=a.source_root.resolve(strict=True);ROOT=D/'root'
 if D.is_relative_to(SOURCE) or not (SOURCE/'system/etc/keal_vm-boot-libraries.list').is_file():p.error('expected a separate Keal-VM developer guest image')
 D.mkdir(mode=0o700,parents=True,exist_ok=False)
else:
 ROOT=default/'root';SOURCE=R/'diagnostics/boot-root'
 D.mkdir(parents=True,exist_ok=True);ROOT.parent.mkdir(parents=True,exist_ok=True)
fixture_lock=(ROOT.parent/'probe.lock').open('a')
try:fcntl.flock(fixture_lock.fileno(),fcntl.LOCK_EX|fcntl.LOCK_NB)
except BlockingIOError:raise SystemExit('Isolated installd fixture already owned; refusing concurrent mutation')
# Copy immutable image components and exclude existing mutable data.
if not ROOT.exists():
 skip={'data','ipc'} if a.source_root else {'data'}
 shutil.copytree(SOURCE,ROOT,copy_function=shutil.copy2,ignore=lambda p,names:skip if Path(p)==SOURCE else (),symlinks=True)
 (ROOT/'data').mkdir()
for relative in ['data/app','data/misc/user/0','data/misc/installd','data/system','data/user/0','data/user_de/0','mnt/asec','mnt/expand','storage']:(ROOT/relative).mkdir(parents=True,exist_ok=True)
ORIGINAL=R/'redroid15/fullroot/system/bin/installd';BINARY=D/'liboriginalinstalld.so';shutil.copyfile(ORIGINAL,BINARY);BINARY.chmod(0o700)
libs=[str(N)]+[str(ROOT/x.lstrip('/')) for x in (ROOT/'system/etc/keal_vm-boot-libraries.list').read_text().splitlines() if x and not x.startswith('#')]
config=D/'ld.config.txt';aliases=['keal_vm_guest','system','com_android_runtime','com_android_art','com_android_i18n','com_android_conscrypt']
aliases=list(dict.fromkeys(aliases+[x.name.replace('.','_') for x in (ROOT/'apex').iterdir() if x.name.startswith('com.')]))
lines=['dir.probe = '+str(D),'dir.probe = '+str(N),'[probe]','additional.namespaces = '+','.join(aliases),'namespace.default.isolated = true','namespace.default.visible = true','namespace.default.search.paths = '+':'.join(libs),'namespace.default.permitted.paths = '+':'.join(map(str,[ROOT,N,D]))]
for alias in aliases:lines += [f'namespace.{alias}.isolated = true',f'namespace.{alias}.visible = true',f'namespace.{alias}.permitted.paths = '+':'.join(map(str,[ROOT,N,D])),f'namespace.{alias}.search.paths = '+':'.join(libs),f'namespace.{alias}.links = default',f'namespace.{alias}.link.default.allow_all_shared_libs = true']
config.write_text('\n'.join(lines)+'\n')
env={'PATH':'/system/bin','TZ':'UTC','LANG':'en_US.UTF-8','LD_CONFIG_FILE':str(config),'LD_LIBRARY_PATH':':'.join(libs),'LD_PRELOAD':str(N/'libguestdiag.so')+':'+str(N/'libguestboot.so'),'KEAL_VM_GUEST_ROOT':str(ROOT),'KEAL_VM_GUEST_ROOT_REAL':str(ROOT),'KEAL_VM_NATIVE_DIR':str(N),'KEAL_VM_NATIVE_DIR_REAL':str(N),'KEAL_VM_BOOT_LOG_DIR':str(D),'KEAL_VM_BINDER_SOCKET':'keal_vm.installd50.'+secrets.token_hex(8),'KEAL_VM_BINDER_TOKEN':secrets.token_hex(16),'KEAL_VM_PROPERTY_FILE':str(D/('private-properties-'+str(time.time_ns())+'.area'))}
for key,tail in {'ANDROID_ROOT':'system','ANDROID_ART_ROOT':'apex/com.android.art','ANDROID_RUNTIME_ROOT':'apex/com.android.runtime','ANDROID_I18N_ROOT':'apex/com.android.i18n','ANDROID_TZDATA_ROOT':'apex/com.android.tzdata','ANDROID_DATA':'data','ASEC_MOUNTPOINT':'mnt/asec','ANDROID_EXPAND':'mnt/expand','ANDROID_STORAGE':'storage'}.items():env[key]=str(ROOT/tail)
if a.single_uid:env['KEAL_VM_BOOT_ROLE']='installd'
children=[];result={'scope':'isolated Termux original-daemon development probe, NOT App UID acceptance','actual_uid':os.getuid(),'source_root':str(SOURCE),'test_root':str(ROOT),'original_ELF_sha256':hashlib.sha256(ORIGINAL.read_bytes()).hexdigest(),'full_Android_boot_verified':False,'logical_chown_profile':a.single_uid,'kernel_UID_override':False,'multi_UID_isolation':False}
try:
 if a.apk:
  with zipfile.ZipFile(a.apk) as packaged:
   for name in ['libguestlinker.so','libguestapp_process.so','libguestboot.so','libguestbinderbroker.so','libguestdiag.so']:
    assert hashlib.sha256(packaged.read('lib/arm64-v8a/'+name)).hexdigest()==hashlib.sha256((N/name).read_bytes()).hexdigest(),name
   assert packaged.read('lib/arm64-v8a/libguestinstalld.so')==BINARY.read_bytes()
  with a.apk.open('rb') as f:result['apk_sha256']=hashlib.file_digest(f,'sha256').hexdigest()
  result['exact_signed_APK_modules_verified']=True
 broker_env=dict(env);broker_env.pop('LD_PRELOAD')
 with (D/'broker.stdout').open('wb') as out,(D/'broker.stderr').open('wb') as err:
  broker=subprocess.Popen([N/'libguestlinker.so',N/'libguestbinderbroker.so'],env=broker_env,stdout=out,stderr=err,start_new_session=True);children.append(broker)
 deadline=time.monotonic()+6
 while time.monotonic()<deadline:
  if 'PRIVATE_BINDER_BROKER_READY' in (D/'broker.stderr').read_text(errors='replace'):break
  if broker.poll() is not None:raise RuntimeError('broker died before ready')
  time.sleep(.02)
 else:raise RuntimeError('broker readiness deadline')
 if a.owner_boundaries:
  cc=R/'.toolchain/android-sdk/ndk/30.0.15729638/toolchains/llvm/prebuilt/linux-arm64/bin/aarch64-linux-android35-clang'
  test=D/'owner-preload-test';subprocess.run([cc,'-O2','-Wall','-Wextra',R/'tests/installd_owner_preload_test.c','-o',test],check=True)
  result['owner_boundary_cases']={}
  for role,mode in [('installd','on'),('installd-rpc-test','off')]:
   boundary_env=dict(env);boundary_env['KEAL_VM_BOOT_ROLE']=role
   with (D/('boundary-'+mode+'.stdout')).open('wb') as out,(D/('boundary-'+mode+'.stderr')).open('wb') as err:
    boundary=subprocess.Popen([N/'libguestlinker.so',test,mode],env=boundary_env,stdout=out,stderr=err,start_new_session=True);children.append(boundary)
   code=boundary.wait(timeout=20);result['owner_boundary_cases'][mode]={'returncode':code,'stdout':(D/('boundary-'+mode+'.stdout')).read_text(errors='replace')}
   if code:raise RuntimeError('owner preload boundary failed: '+mode)
 with (D/'stdout').open('wb') as out,(D/'stderr').open('wb') as err:
  daemon=subprocess.Popen([N/'libguestlinker.so',BINARY],env=env,stdout=out,stderr=err,start_new_session=True);children.append(daemon)
 if a.rpc:
  deadline=time.monotonic()+8
  while time.monotonic()<deadline:
   if 'PRIVATE_SERVICE_REGISTER name=installd ' in (D/'broker.stderr').read_text(errors='replace'):break
   if daemon.poll() is not None:raise RuntimeError('original installd died before RPC test')
   time.sleep(.02)
  else:raise RuntimeError('registration deadline')
  classes=D/'classes';classes.mkdir(exist_ok=True);dex=D/'dex';dex.mkdir(exist_ok=True);sdk=R/'.toolchain/android-sdk';jar=sdk/'platforms/android-35/android.jar'
  subprocess.run(['javac','-source','8','-target','8','-classpath',str(jar),'-d',str(classes),str(R/'tests/OriginalInstalldRpcProbe.java')],check=True)
  subprocess.run(['java','-cp',str(sdk/'build-tools/35.0.0/lib/d8.jar'),'com.android.tools.r8.D8','--lib',str(jar),'--min-api','29','--output',str(dex),str(classes/'OriginalInstalldRpcProbe.class')],check=True)
  (dex/'classes.dex').chmod(0o444)
  java_env=dict(env);java_env['KEAL_VM_BOOT_ROLE']='installd-rpc-test';java_env['CLASSPATH']=str(dex/'classes.dex')
  entries=[x for x in (ROOT/'system/etc/keal_vm-bootclasspath.list').read_text().splitlines() if x and not x.startswith('#')]
  java_env['BOOTCLASSPATH']=':'.join(str(ROOT/x.lstrip('/')) for x in entries)
  with (D/'rpc.stdout').open('wb') as out,(D/'rpc.stderr').open('wb') as err:
   probe=subprocess.Popen([N/'libguestlinker.so',N/'libguestapp_process.so','-Xint','-Xusejit:false','-Xnoimage-dex2oat','-Ximage:'+str(ROOT/'data/keal_vm-no-image.art'),'-Xbootclasspath-locations:'+':'.join(entries),str(ROOT/'system/bin'),'OriginalInstalldRpcProbe',str(ROOT)],env=java_env,stdout=out,stderr=err,start_new_session=True);children.append(probe)
  result['rpc_probe_exit']=probe.wait(timeout=45);result['rpc_stdout']=(D/'rpc.stdout').read_text(errors='replace')
  result['rpc_operations_verified']=False;result['in_guest_APK_install_run_verified']=False
  result['rpc_original_UID_denial_observed']='UID '+str(os.getuid())+' is not expected UID 1000' in result['rpc_stdout']
  paths=[ROOT/x/'keal.vm.installdprobe' for x in ['data/user/0','data/user_de/0']]
  result['rpc_create_app_data_directories_exist']=all(x.is_dir() for x in paths)
  result['rpc_any_app_data_entry']=any(os.path.lexists(x) for x in paths)
  if a.require_original_rpc_denial:
   assert result['rpc_probe_exit']==0 and result['rpc_original_UID_denial_observed'] and not result['rpc_any_app_data_entry'],'original denial/absence regression changed; inspect real result'
   assert result['rpc_stdout'].count('UID '+str(os.getuid())+' is not expected UID 1000')==4,'four original RPC denial paths required'
   result['expected_original_rpc_denial_regression_verified']=True
 try:daemon.wait(timeout=10)
 except subprocess.TimeoutExpired:result['deadline_reached']=True
 result['returncode']=daemon.poll();result['registered_installd']='PRIVATE_SERVICE_REGISTER name=installd ' in (D/'broker.stderr').read_text(errors='replace');result['stderr']=(D/'stderr').read_text(errors='replace')
 st=(ROOT/'data/misc/user/0').stat();result['actual_private_user_directory_uid']=st.st_uid;result['actual_private_user_directory_gid']=st.st_gid
finally:
 for child in reversed(children):
  if child.poll() is None:os.killpg(child.pid,signal.SIGKILL)
  child.wait(timeout=5)
 (D/'result.json').write_text(json.dumps(result,indent=2));print(json.dumps(result,indent=2))
