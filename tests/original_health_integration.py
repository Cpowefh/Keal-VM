#!/usr/bin/env python3
"""Exact shipped HAL + shim + broker + original ART, explicit protocol fixtures only.
No host battery collection; ordinary Termux UID results are NOT App-UID validation.
"""
from pathlib import Path
import argparse,fcntl,hashlib,json,os,secrets,subprocess,tarfile,time,zipfile
p=argparse.ArgumentParser();p.add_argument('--apk',type=Path,required=True);p.add_argument('--guest-root',type=Path,required=True);p.add_argument('--work-dir',type=Path,required=True);a=p.parse_args()
r=Path(__file__).resolve().parents[1]
lockfile=r/'diagnostics/apex-service-20261203/canonical-regression.lock'
lockfile.parent.mkdir(parents=True,exist_ok=True)
fixture_lock=lockfile.open('a')
try:fcntl.flock(fixture_lock.fileno(),fcntl.LOCK_EX|fcntl.LOCK_NB)
except BlockingIOError:raise SystemExit('Canonical/development fixture already owned; no changes made.')
w=a.work_dir.resolve();w.mkdir(exist_ok=False,parents=True);root=a.guest_root.resolve();n=w/'native';n.mkdir();sdk=r/'.toolchain/android-sdk';cc=sdk/'ndk/30.0.15729638/toolchains/llvm/prebuilt/linux-arm64/bin/aarch64-linux-android35-clang';bt=sdk/'build-tools/35.0.0';platform=sdk/'platforms/android-35/android.jar';children=[]
def cmd(tag,args):
 with (w/(tag+'.log')).open('wb') as log:subprocess.run(list(map(str,args)),stdout=log,stderr=subprocess.STDOUT,check=True)
def launch(tag,args,env):
 child=subprocess.Popen(list(map(str,args)),env=env,stdout=(w/(tag+'.stdout')).open('wb'),stderr=(w/(tag+'.stderr')).open('wb'),start_new_session=True);children.append(child);return child
def wait(tag,child,file,text):
 end=time.monotonic()+15
 while time.monotonic()<end:
  if file.exists() and text in file.read_text(errors='replace'):return
  if child.poll() is not None:raise RuntimeError(tag+' exited: '+str(child.returncode))
  time.sleep(.025)
 raise RuntimeError(tag+' startup deadline')
result={'full_Android_boot_verified':False,'installed_App_UID_test':False,'actual_host_BatteryManager_measurements_verified':False,'fixture_only':True}
try:
 with zipfile.ZipFile(a.apk) as z:
  for name in z.namelist():
   if name.startswith('lib/arm64-v8a/'):
    dest=n/Path(name).name;dest.write_bytes(z.read(name));dest.chmod(0o700)
 assert (n/'libguesthealthservice.so').read_bytes()==(r/'redroid15/fullroot/vendor/bin/hw/android.hardware.health-service.example').read_bytes()
 result['unmodified_original_HAL_sha256']=hashlib.sha256((n/'libguesthealthservice.so').read_bytes()).hexdigest()
 classes=w/'classes';classes.mkdir();dex=w/'dex';dex.mkdir();cmd('javac',['javac','-source','8','-target','8','-classpath',platform,'-d',classes,r/'tests/OriginalHealthProbe.java']);cmd('d8',['java','-cp',bt/'lib/d8.jar','com.android.tools.r8.D8','--min-api','29','--lib',platform,'--output',dex,*classes.rglob('*.class')]);(dex/'classes.dex').chmod(0o400)
 logical=lambda name:[x for x in (root/'system/etc'/name).read_text().splitlines() if x and not x.startswith('#')]
 bcp=logical('keal_vm-bootclasspath.list');libs=[str(n)]+[str(root/x.lstrip('/')) for x in logical('keal_vm-boot-libraries.list')]+[str(root/'vendor/lib64'),str(root/'vendor/lib64/hw')]
 aliases=list(dict.fromkeys(['keal_vm_guest','system','com_android_runtime','com_android_art','com_android_i18n','com_android_conscrypt']+[x.name.replace('.','_') for x in (root/'apex').iterdir() if x.name.startswith('com.')]))
 cfg=w/'ld.config.txt';allowed=':'.join(map(str,[root,n,w]));lines=[f'dir.health = {n}','[health]','additional.namespaces = '+','.join(aliases),'namespace.default.isolated = true','namespace.default.visible = true','namespace.default.search.paths = '+':'.join(libs),'namespace.default.permitted.paths = '+allowed]
 for alias in aliases:lines += [f'namespace.{alias}.isolated = true',f'namespace.{alias}.visible = true',f'namespace.{alias}.permitted.paths = '+allowed,f'namespace.{alias}.links = default',f'namespace.{alias}.link.default.allow_all_shared_libs = true']
 cfg.write_text('\n'.join(lines)+'\n')
 battery=w/'host_battery';generation=battery/'sample-1-1';supply=generation/'power_supply/host_battery';supply.mkdir(parents=True)
 values={'type':'Battery','present':'1','status':'Charging','health':'Good','capacity':'41','voltage_now':'4123000','temp':'287','technology':'fixture-Li-ion','current_now':'123456','current_avg':'234567','charge_counter':'2345678'}
 for k,v in values.items():(supply/k).write_text(v+'\n')
 ac=generation/'power_supply/host_ac';ac.mkdir();(ac/'type').write_text('Mains\n');(ac/'online').write_text('1\n')
 def fresh():
  now=int(time.clock_gettime(time.CLOCK_BOOTTIME)*1000);temp=battery/'current.tmp';temp.write_text('HOST_BATTERY_API_V1\n'+str(now)+'\nsample-1-1\n');os.replace(temp,battery/'current')
 fresh();token=secrets.token_hex(16)
 env={'PATH':'/system/bin','TZ':'UTC','LANG':'C.UTF-8','LD_CONFIG_FILE':str(cfg),'LD_LIBRARY_PATH':':'.join(libs),'LD_PRELOAD':str(n/'libguestdiag.so')+':'+str(n/'libguestboot.so'),'KEAL_VM_GUEST_ROOT':str(root),'KEAL_VM_GUEST_ROOT_REAL':str(root),'KEAL_VM_NATIVE_DIR':str(n),'KEAL_VM_NATIVE_DIR_REAL':str(n),'KEAL_VM_BOOT_LOG_DIR':str(w),'KEAL_VM_BINDER_SOCKET':'keal_vm.health.'+str(os.getpid())+'.'+token[:12],'KEAL_VM_BINDER_TOKEN':token,'KEAL_VM_PROPERTY_FILE':str(w/'properties.area'),'KEAL_VM_ORIGINAL_HEALTH':'1','KEAL_VM_HOST_BATTERY_DIR':str(battery),'BOOTCLASSPATH':':'.join(str(root/x.lstrip('/')) for x in bcp),'CLASSPATH':str(dex/'classes.dex')+':'+':'.join(str(root/x.lstrip('/')) for x in logical('keal_vm-systemserverclasspath.list'))}
 for key,tail in {'ANDROID_ROOT':'system','ANDROID_ART_ROOT':'apex/com.android.art','ANDROID_RUNTIME_ROOT':'apex/com.android.runtime','ANDROID_I18N_ROOT':'apex/com.android.i18n','ANDROID_TZDATA_ROOT':'apex/com.android.tzdata','ANDROID_DATA':'data'}.items():env[key]=str(root/tail)
 linker=n/'libguestlinker.so';be=dict(env);be.pop('LD_PRELOAD');broker=launch('broker',[linker,n/'libguestbinderbroker.so'],be);wait('broker',broker,w/'broker.stderr','PRIVATE_BINDER_BROKER_READY')
 health=launch('health',[linker,n/'libguesthealthservice.so'],env);wait('health',health,w/'broker.stderr','PRIVATE_SERVICE_REGISTER name=android.hardware.health.IHealth/default ')
 fresh();probe=launch('probe',[linker,n/'libguestapp_process.so','-Xint','-Xusejit:false','-Xnoimage-dex2oat','-Ximage:'+str(root/'data/keal_vm-no-image.art'),'-Xbootclasspath-locations:'+':'.join(bcp),root/'system/bin','OriginalHealthProbe','fixture'],env)
 code=probe.wait(timeout=30);assert code==0,'Original HAL fixture probe failed: '+str(code)
 assert 'ORIGINAL_HEALTH_API_VIEW_FIXTURE_OK' in (w/'probe.stdout').read_text()
 result['unmodified_original_HAL_consumed_API_view_fixture_through_real_private_Binder']=True
 # Publish a different immutable generation, then exercise ORIGINAL IHealth.update.
 previous=generation;generation=battery/'sample-2-2';import shutil;shutil.copytree(previous,generation)
 supply=generation/'power_supply/host_battery';(supply/'capacity').write_text('61\n');(supply/'status').write_text('Discharging\n');(supply/'current_now').write_text('-123456\n');(supply/'current_avg').write_text('-234567\n');(generation/'power_supply/host_ac/online').write_text('0\n')
 now=int(time.clock_gettime(time.CLOCK_BOOTTIME)*1000);temp=battery/'current.tmp';temp.write_text('HOST_BATTERY_API_V1\n'+str(now)+'\nsample-2-2\n');os.replace(temp,battery/'current')
 updated=launch('probe-updated',[linker,n/'libguestapp_process.so','-Xint','-Xusejit:false','-Xnoimage-dex2oat','-Ximage:'+str(root/'data/keal_vm-no-image.art'),'-Xbootclasspath-locations:'+':'.join(bcp),root/'system/bin','OriginalHealthProbe','updated'],env)
 assert updated.wait(timeout=30)==0 and 'changed_snapshot=true' in (w/'probe-updated.stdout').read_text(),'Original HAL snapshot update failed'
 result['original_IHealth_update_consumed_new_immutable_generation_and_exact_signed_current_and_charger_state']=True
 result['returncode']=0
except BaseException as error:
 result.update(returncode=1,error=repr(error));raise
finally:
 for child in reversed(children):
  if child.poll() is None:
   os.killpg(child.pid,15)
   try:child.wait(timeout=3)
   except subprocess.TimeoutExpired:os.killpg(child.pid,9);child.wait(timeout=5)
 (w/'result.json').write_text(json.dumps(result,indent=2)+'\n')
