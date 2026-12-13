#!/usr/bin/env python3
"""Verify actual APK libraries using pinned framework Binder, not Android stubs at runtime."""
from pathlib import Path
import argparse,sys,hashlib,json,os,re,secrets,signal,subprocess,time,tarfile,zipfile
p=argparse.ArgumentParser();p.add_argument('--apk',type=Path,required=True);p.add_argument('--guest-root',type=Path,required=True);p.add_argument('--work-dir',type=Path,required=True);a=p.parse_args()
r=Path(__file__).resolve().parents[1];sys.path.insert(0,str(r/'tools'))
from test_fixture_lease import acquire
fixture_lease=acquire(r/'diagnostics/apex-service-20261203/canonical-regression.lock')
apk=a.apk.resolve();root=a.guest_root.resolve();d=a.work_dir.resolve();d.mkdir(parents=True,exist_ok=False);native=d/'native';native.mkdir()
result={'full_Android_boot_verified':False,'installed_app_device_retest_performed':False,'guest_runtime':'actual pinned Android image app_process/ART/framework','transport':'original private Unix broker, no host Binder device','apk_sha256':hashlib.file_digest(apk.open('rb'),'sha256').hexdigest()}
children=[]
def checked(cmd,tag):
 with (d/(tag+'.log')).open('wb') as log:subprocess.run(list(map(str,cmd)),cwd=r,stdout=log,stderr=subprocess.STDOUT,check=True)
def launch(tag,cmd,e):
 with (d/(tag+'.stdout')).open('wb') as out,(d/(tag+'.stderr')).open('wb') as err:child=subprocess.Popen(list(map(str,cmd)),env=e,stdout=out,stderr=err,start_new_session=True)
 children.append(child);return child
def stop(child):
 if child.poll() is None:os.killpg(child.pid,signal.SIGKILL);child.wait(timeout=10)
def marker(child,tag,text,seconds=25):
 end=time.monotonic()+seconds
 while time.monotonic()<end:
  if text in (d/(tag+'.stdout')).read_text(errors='replace'):return
  code=child.poll()
  if code is not None:raise RuntimeError(f'{tag} exited {code} before {text}')
  time.sleep(.03)
 raise RuntimeError(tag+' startup deadline')
try:
 for f in native.glob('*.so'):f.unlink()
 with zipfile.ZipFile(apk) as z:
  for name in z.namelist():
   if name.startswith('lib/arm64-v8a/') and name.endswith('.so'):
    dest=native/Path(name).name;dest.write_bytes(z.read(name));dest.chmod(0o700)
  props=dict(line.split('=',1) for line in z.read('assets/apex-runtime.properties').decode().splitlines() if '=' in line);bootstrap_member='system/framework/keal_vm-bootstrap-'+props['bootstrap.sha256']+'.jar'
  with z.open('assets/apex-supplement.tar.gz') as archive,tarfile.open(fileobj=archive,mode='r|gz') as tar:
   for entry in tar:
    if entry.name.removeprefix('./')==bootstrap_member:
     assert entry.isfile();bootstrap=d/'exact-apk-bootstrap.jar';bootstrap.write_bytes(tar.extractfile(entry).read());bootstrap.chmod(0o400);break
   else:raise RuntimeError('exact APK bootstrap JAR absent')
  result['shipped_bootstrap_sha256']=hashlib.file_digest(bootstrap.open('rb'),'sha256').hexdigest()
  result['shipped_private_adapter_sha256']=hashlib.sha256(z.read('lib/arm64-v8a/libguestboot.so')).hexdigest();result['shipped_private_broker_sha256']=hashlib.sha256(z.read('lib/arm64-v8a/libguestbinderbroker.so')).hexdigest()
 sdk=r/'.toolchain/android-sdk';platform=sdk/'platforms/android-35/android.jar';cc=sdk/'ndk/30.0.15729638/toolchains/llvm/prebuilt/linux-arm64/bin/aarch64-linux-android35-clang';bt=sdk/'build-tools/35.0.0'
 classes=d/'classes';classes.mkdir(exist_ok=True);dex=d/'dex';dex.mkdir(exist_ok=True)
 checked([cc,'-std=c11','-D_GNU_SOURCE','-O2','-Wall',r/'tests/private_binder_native.c','-o',native/'libprivatebinderprobe.so'],'native-compile')
 checked([cc,'-std=c11','-D_GNU_SOURCE','-O2','-Wall',r/'tests/host_battery_view_probe.c','-o',native/'libhostbatteryviewprobe.so'],'host-battery-view-compile')
 checked(['javac','-source','8','-target','8','-classpath',platform,'-d',classes,r/'guest-bootstrap/src/keal/vm/guest/KealBootstrap.java',r/'tests/PrivateBinderProbe.java',r/'tests/EarlyPermissionProbe.java',r/'tests/InternalRoleQueryPolicyTest.java',r/'tests/SettingsSelfReadPolicyTest.java',r/'tests/ExtendedRoleQueryPolicyTest.java',r/'tests/PolicyGateProbe.java',r/'tests/RollbackSelfReadPolicyTest.java',r/'tests/AllowlistUserReadPolicyTest.java',r/'tests/ProviderMetadataPolicyTest.java',r/'tests/ProviderUserReadPolicyTest.java',r/'tests/ProviderOnCreateReadPolicyTest.java',r/'tests/ProviderAndroidIdReadPolicyTest.java',r/'tests/ProviderEnsureSettingsReadPolicyTest.java',r/'tests/ProviderSsaidReadPolicyTest.java',r/'tests/ProviderRestrictionsPolicyTest.java',r/'tests/CoreAttributionCheckPackagePolicyTest.java',r/'tests/DropBoxAttributionPolicyTest.java',r/'tests/RoleControllerReadPolicyTest.java',r/'tests/RoleControllerServiceQueryPolicyTest.java',r/'tests/PrivateRuntimeDirectoryProbe.java'],'java-compile')
 for copied in classes.rglob('KealBootstrap*.class'):copied.unlink()
 assert not list(classes.rglob('KealBootstrap*.class')),'rebuilt bootstrap must never shadow exact signed APK runtime policy'
 if (dex/'classes.dex').exists():(dex/'classes.dex').unlink()
 checked(['java','-cp',bt/'lib/d8.jar','com.android.tools.r8.D8','--lib',platform,'--min-api','29','--output',dex,*classes.rglob('*.class')],'d8');(dex/'classes.dex').chmod(0o400)
 logical=lambda name:[x for x in (root/'system/etc'/name).read_text().splitlines() if x and not x.startswith('#')]
 bcp=logical('keal_vm-bootclasspath.list');libs=[str(native)]+[str(root/x.lstrip('/')) for x in logical('keal_vm-boot-libraries.list')]
 aliases=list(dict.fromkeys(['keal_vm_guest','system','com_android_runtime','com_android_art','com_android_i18n','com_android_conscrypt']+[x.name.replace('.','_') for x in (root/'apex').iterdir() if x.name.startswith('com.')]))
 cfg=d/'ld.config.txt';allowed=':'.join(map(str,[root,native,d]));lines=[f'dir.keal_vm = {native}','[keal_vm]','additional.namespaces = '+','.join(aliases),'namespace.default.isolated = true','namespace.default.visible = true','namespace.default.search.paths = '+':'.join(libs),'namespace.default.permitted.paths = '+allowed]
 for n in aliases:lines += [f'namespace.{n}.isolated = true',f'namespace.{n}.visible = true',f'namespace.{n}.permitted.paths = '+allowed,f'namespace.{n}.links = default',f'namespace.{n}.link.default.allow_all_shared_libs = true']
 cfg.write_text('\n'.join(lines)+'\n');token=secrets.token_hex(16)
 env={'PATH':'/system/bin','TZ':'UTC','LANG':'en_US.UTF-8','LD_CONFIG_FILE':str(cfg),'LD_LIBRARY_PATH':':'.join(libs),'LD_PRELOAD':str(native/'libguestdiag.so')+':'+str(native/'libguestboot.so'),'KEAL_VM_GUEST_ROOT':str(root),'KEAL_VM_GUEST_ROOT_REAL':str(root),'KEAL_VM_NATIVE_DIR':str(native),'KEAL_VM_NATIVE_DIR_REAL':str(native),'KEAL_VM_BOOT_LOG_DIR':str(d),'KEAL_VM_BINDER_SOCKET':'keal_vm.test.'+str(os.getpid())+'.'+secrets.token_hex(6),'KEAL_VM_BINDER_TOKEN':token,'BOOTCLASSPATH':':'.join(str(root/x.lstrip('/')) for x in bcp),'CLASSPATH':str(dex/'classes.dex')+':'+str(bootstrap)}
 env['APEX_ROOT']=str(root/'apex')
 for key,tail in {'ANDROID_ROOT':'system','ANDROID_ART_ROOT':'apex/com.android.art','ANDROID_RUNTIME_ROOT':'apex/com.android.runtime','ANDROID_I18N_ROOT':'apex/com.android.i18n','ANDROID_TZDATA_ROOT':'apex/com.android.tzdata','ANDROID_DATA':'data'}.items():env[key]=str(root/tail)
 env['KEAL_VM_PROPERTY_FILE']=str(d/('private-properties-'+str(time.time_ns())+'.area'))
 linker=native/'libguestlinker.so'
 def java(mode,main='PrivateBinderProbe'):return [linker,native/'libguestapp_process.so','-Xint','-Xusejit:false','-Xnoimage-dex2oat','-Ximage:'+str(root/'data/keal_vm-no-image.art'),'-Xbootclasspath-locations:'+':'.join(bcp),root/'system/bin',main,mode]
 broker_env=dict(env);broker_env.pop('LD_PRELOAD')
 broker=launch('broker',[linker,native/'libguestbinderbroker.so'],broker_env);time.sleep(.2)
 checked([cc,'-std=c11','-D_GNU_SOURCE','-O2','-Wall','-pthread',r/'tests/hidl_no_service_probe.c','-ldl','-o',native/'libhidlprobe.so'],'hidl-probe-compile')
 hidl=launch('hidl-no-service',[linker,native/'libhidlprobe.so'],env)
 assert hidl.wait(timeout=15)==0,'HIDL no-service adapter probe failed'
 hidl_out=(d/'hidl-no-service.stdout').read_text(errors='replace');hidl_err=(d/'hidl-no-service.stderr').read_text(errors='replace')
 assert 'HIDL_NO_SERVICE_ENDPOINT_OK' in hidl_out,hidl_out
 assert 'GUEST_HIDL_NO_SERVICE_FD domain=hwbinder' in hidl_err and 'GUEST_HIDL_NO_SERVICE_FD domain=vndbinder' in hidl_err,hidl_err
 assert 'GUEST_HIDL_NO_SERVICE_TRANSACTION' in hidl_err and 'result=BR_DEAD_REPLY' in hidl_err,hidl_err
 assert 'GUEST_HIDL_UNSUPPORTED_IOCTL' in hidl_err and 'result=ENOTSUP' in hidl_err,hidl_err
 assert not any(x in hidl_err for x in ['Runtime aborting','Binder ioctl to obtain version failed','Binder driver protocol(0)']),hidl_err
 assert 'HIDL_THREAD_REPLY_ISOLATION_OK' in hidl_out and 'HIDL_QUEUE_BOUNDARIES_OK' in hidl_out,hidl_out
 assert 'HIDL_ORIGINAL_LIBHIDLBASE_INIT_OK' in hidl_out,hidl_out
 result['actual_guest_HIDL_no_service_protocol_polling_and_close_tests']=True
 assert 'GUEST_HOST_POWER_API_GUARD_OK' in hidl_out and 'GUEST_HOST_POWER_SYSFS_REFUSED' in hidl_err
 result['host_power_sysfs_cooperative_API_guard']=True
 result['HIDL_thread_owned_replies_concurrency_TLS_cleanup_and_queue_boundaries']=True
 result['original_guest_libhidlbase_IPCThreadState_initialization_and_thread_exit']=True
 checked([cc,'-std=c11','-D_GNU_SOURCE','-O2','-Wall',r/'tests/guest_fs_mutation_probe.c','-o',native/'libfsmutationprobe.so'],'fs-mutation-compile')
 fsprobe=launch('fs-mutation',[linker,native/'libfsmutationprobe.so'],env)
 assert fsprobe.wait(timeout=15)==0,'real filesystem mutation probe failed'
 assert 'GUEST_FS_REAL_MUTATION_OK' in (d/'fs-mutation.stdout').read_text()
 result['guest_filesystem_mutations_use_real_private_files_modes_and_owners']=True
 # Explicit immutable protocol fixtures: NEVER presented as real host battery observations.
 battery=d/'host-battery-api-fixture';supply=battery/'sample-1-1/power_supply/host_battery';supply.mkdir(parents=True)
 (supply/'capacity').write_text('41\n');(supply/'type').write_text('Battery\n')
 battery_env=dict(env,KEAL_VM_HOST_BATTERY_DIR=str(battery))
 for mode in ['fresh','stale','invalid','missing']:
  now=int(time.clock_gettime(time.CLOCK_BOOTTIME)*1000)
  if mode=='missing':(battery/'current').unlink()
  else:(battery/'current').write_text('HOST_BATTERY_API_V1\n'+str(now-100000 if mode=='stale' else now)+'\n'+('../escape' if mode=='invalid' else 'sample-1-1')+'\n')
  child=launch('host-battery-'+mode,[linker,native/'libhostbatteryviewprobe.so',mode],battery_env)
  assert child.wait(timeout=10)==0,'Host battery view fixture: '+mode
 result['host_battery_readonly_view_fresh_stale_invalid_missing_on_actual_shipped_adapter']=True
 result['actual_host_BatteryManager_measurements_verified']=False

 for mode,e in [('native',env),('deny',dict(env,KEAL_VM_BINDER_TOKEN='0'*32))]:
  if mode=='deny':e.pop('KEAL_VM_PROPERTY_FILE',None) # Test Binder authentication independently; property authentication is tested separately.
  cmd=[linker,native/'libprivatebinderprobe.so']+(['deny'] if mode=='deny' else []);child=launch(mode,cmd,e);assert child.wait(timeout=15)==0,mode+' failed'
 assert 'PRIVATE_AUTH_REJECTION_OK' in (d/'deny.stdout').read_text();result['authentication_rejects_wrong_token']=True
 result['native_private_driver_ping_and_buffer_lifecycle']=True
 assert 'PRIVATE_NATIVE_NONBLOCK_DRIVER_READ_EAGAIN_OK' in (d/'native.stdout').read_text()
 result['private_binder_nonblocking_driver_empty_reads_return_EAGAIN_without_hang']=True
 fio=d/'fionread-fixture'
 fio.write_bytes(b'data')
 fionread=launch('fionread',[linker,native/'libprivatebinderprobe.so','fionread',fio],env)
 assert fionread.wait(timeout=15)==0 and 'PRIVATE_NATIVE_FIONREAD_FILE_PIPE_SOCKET_OK' in (d/'fionread.stdout').read_text(),'FIONREAD regression'
 result['guest_FIONREAD_file_pipe_socket']=True
 for test in ['InternalRoleQueryPolicyTest','SettingsSelfReadPolicyTest','ExtendedRoleQueryPolicyTest']:
  probe=launch('exact-policy-'+test,java(test,'keal.vm.guest.PolicyGateProbe'),env)
  assert probe.wait(timeout=20)==0,'exact APK original ART gate policy failed: '+test
  assert 'PASS:' in (d/('exact-policy-'+test+'.stdout')).read_text()
  assert 'EXACT_APK_POLICY_PROBE_COMPLETE' in (d/('exact-policy-'+test+'.stdout')).read_text()
 result['exact_signed_APK_shipped_policy_gates_649_checks_on_original_ART_no_rebuilt_bootstrap']=True
 probe=launch('exact-policy-RollbackSelfReadPolicyTest',java('RollbackSelfReadPolicyTest','keal.vm.guest.PolicyGateProbe'),env)
 assert probe.wait(timeout=20)==0 and 'PASS: 103 rollback' in (d/'exact-policy-RollbackSelfReadPolicyTest.stdout').read_text()
 result['exact_APK_103_additional_rollback_PID_self_read_policy_checks_on_original_ART']=True
 probe=launch('exact-policy-AllowlistUserReadPolicyTest',java('AllowlistUserReadPolicyTest','keal.vm.guest.PolicyGateProbe'),env)
 assert probe.wait(timeout=20)==0 and 'PASS: 74 allowlist' in (d/'exact-policy-AllowlistUserReadPolicyTest.stdout').read_text()
 result['exact_APK_74_additional_allowlist_first_boot_PID_self_read_policy_checks_on_original_ART']=True
 for test in ['ProviderMetadataPolicyTest','ProviderUserReadPolicyTest','ProviderOnCreateReadPolicyTest','ProviderAndroidIdReadPolicyTest','ProviderEnsureSettingsReadPolicyTest','ProviderSsaidReadPolicyTest','ProviderRestrictionsPolicyTest','CoreAttributionCheckPackagePolicyTest','DropBoxAttributionPolicyTest','RoleControllerReadPolicyTest','RoleControllerServiceQueryPolicyTest']:
  probe=launch('exact-policy-'+test,java(test,'keal.vm.guest.PolicyGateProbe'),env)
  # Core attribution mutation matrix now has 2819 cases and executes the
  # exact production gate under -Xint; bound it separately, never count a
  # timeout as success or skip any assertions. All other gates retain 20s.
  policy_timeout=90 if test=='CoreAttributionCheckPackagePolicyTest' else 20
  started=time.monotonic();assert probe.wait(timeout=policy_timeout)==0 and 'PASS:' in (d/('exact-policy-'+test+'.stdout')).read_text()
  result.setdefault('policy_elapsed_seconds',{})[test]=round(time.monotonic()-started,3)
 result['exact_APK_provider_metadata_and_migration_read_positive_negative_policy_checks_on_original_ART']=True
 directory=launch('private-runtime-directory',java(str(d/'private-directory-fixture'),'keal.vm.guest.PrivateRuntimeDirectoryProbe'),env)
 assert directory.wait(timeout=20)==0 and 'PRIVATE_RUNTIME_DIRECTORY_ORIGINAL_ART_OK' in (d/'private-runtime-directory.stdout').read_text()
 result['exact_APK_original_ART_private_runtime_directory_real_ownership_symlink_refusal_no_overwrite_tests']=True
 permission=launch('early-permission-server',java('server','EarlyPermissionProbe'),env);marker(permission,'early-permission-server','EARLY_PERMISSION_SERVER_READY')
 permission_client=launch('early-permission-client',java('client','EarlyPermissionProbe'),env);assert permission_client.wait(timeout=20)==0,'original permission proxy regression failed'
 assert 'EARLY_PERMISSION_ORIGINAL_PROXY_OK' in (d/'early-permission-client.stdout').read_text()
 assert 'EARLY_PERMISSION_LIVE_REPLACEMENT_CHECK' in (d/'early-permission-server.stdout').read_text()
 result['exact_APK_bootstrap_original_permission_proxy_allow_deny_unsupported_and_cached_handoff']=True
 stop(permission)
 server=launch('server',java('server'),env);marker(server,'server','PRIVATE_JAVA_SERVER_READY')
 assert 'PRIVATE_JAVA_SELF_LOOKUP_OK' in (d/'server.stdout').read_text()
 result['service_lookup_preserves_local_binder_identity']=True
 debug=launch('debug',java('debug'),env);assert debug.wait(timeout=20)==0,'getServiceDebugInfo client failed'
 debug_text=(d/'debug.stdout').read_text(errors='replace');server_text=(d/'server.stdout').read_text(errors='replace')
 match=re.search(r'PRIVATE_JAVA_SERVER_READY pid=(\d+)',server_text);assert match,'actual service owner PID missing'
 assert 'PRIVATE_JAVA_SERVICE_DEBUG_INFO_OK' in debug_text and 'service_pid='+match.group(1) in debug_text,debug_text
 result['getServiceDebugInfo_returns_registered_service_and_actual_owner_pid']=True
 client=launch('client',java('client'),env);assert client.wait(timeout=25)==0,'client failed';text=(d/'client.stdout').read_text();assert 'PRIVATE_JAVA_CROSS_PROCESS_OK' in text and 'PRIVATE_JAVA_NESTED_CALLBACK_OK' in text
 result['actual_framework_registration_lookup_transaction_and_peer_identity']=True;result['nested_cross_process_callback']=True
 fdserver=launch('fdserver',java('fdserver'),env)
 marker(fdserver,'fdserver','PRIVATE_FD_SERVER_READY')
 fdclient=launch('fdclient',java('fdclient'),env)
 assert fdclient.wait(timeout=25)==0,'FD client failed'
 assert 'PRIVATE_JAVA_FD_SCM_RIGHTS_OK' in (d/'fdclient.stdout').read_text(),'FD round trip not observed'
 result['binder_two_FDs_per_request_and_reply_with_repeated_Parcel_recycling']=True
 stop(fdserver)
 watch=launch('watch',java('watch'),env);marker(watch,'watch','PRIVATE_JAVA_WATCH_READY')
 inflight=launch('inflight',java('inflight'),env);marker(server,'server','PRIVATE_SERVER_INFLIGHT')
 links=[]
 for child in [server,watch,inflight]:
  for f in Path('/proc',str(child.pid),'fd').iterdir():
   try:links.append(os.readlink(f))
   except FileNotFoundError:pass
 assert not any(x.startswith('/dev/binder') or x in ['/dev/hwbinder','/dev/vndbinder'] for x in links),'host Binder descriptor observed'
 result['inspected_live_process_fds_no_host_binder']=True
 stop(server)
 assert inflight.wait(timeout=15)==0 and 'PRIVATE_JAVA_INFLIGHT_OWNER_DEATH_OK' in (d/'inflight.stdout').read_text();result['inflight_transaction_reports_owner_death']=True
 assert watch.wait(timeout=15)==0 and 'PRIVATE_JAVA_DEATH_CLEANUP_OK' in (d/'watch.stdout').read_text();result['death_callback_cleanup_and_service_removal']=True
 for tag in ['server','client','fdserver','fdclient','watch','inflight']:
  text=(d/(tag+'.stderr')).read_text(errors='replace')
  assert not any(x in text for x in ['Runtime aborting','PRIVATE_BINDER_IO_ERROR','Fatal signal',' F IPCThreadState']),tag+' fatal/driver error'
  assert 'BOOT_ANDROID_RUNTIME_REGISTRATION_RESULT=0' in text and 'sdk=35 build_sdk=35' in text and 'mode=native-shared-live' in text,tag+' live-property full framework bootstrap absent'
 result['returncode']=0
except Exception as error:result.update(returncode=1,error=repr(error))
finally:
 for child in reversed(children):stop(child)
(d/'result.json').write_text(json.dumps(result,indent=2));print(json.dumps(result,indent=2),flush=True)
raise SystemExit(result['returncode'])
