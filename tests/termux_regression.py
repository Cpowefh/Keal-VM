#!/usr/bin/env python3
"""Current production APK verification. A passed suite NEVER means Android boot completed."""
from pathlib import Path
import fcntl,hashlib,json,os,re,subprocess,sys,time,zipfile,shutil
r=Path(__file__).resolve().parents[1];sys.path.insert(0,str(r/'tools'))
from managed_test_artifacts import archive_installer_fixture
subprocess.run([sys.executable,r/'tools/check_prerequisites.py','regression'],check=True)
d=r/'diagnostics/apex-service-20261203';d.mkdir(parents=True,exist_ok=True);u=d/'units';u.mkdir(parents=True,exist_ok=True);integration=d/'integration';integration.mkdir(parents=True,exist_ok=True)
# All paths below are managed test fixtures. One canonical runner at a time;
# otherwise extraction/fixture replacement could race another real guest run.
regression_lock=(d/'canonical-regression.lock').open('a')
try:fcntl.flock(regression_lock.fileno(),fcntl.LOCK_EX|fcntl.LOCK_NB)
except BlockingIOError:raise SystemExit('Another canonical regression is already running; no fixtures changed.')
apk=r/'build-manual/Keal-VM-signed.apk';baseline=r/'tests/fixtures/external/baseline-v9.apk';sdk=r/'.toolchain/android-sdk';bt=sdk/'build-tools/35.0.0'
result={'started_epoch':time.time(),'full_Android_boot_verified':False,'installed_app_device_retest_performed':False,'environment':'native Termux ordinary UID; not the installed Keal-Vm application UID'}
def run(tag,args,environment=None,timeout=180):
 out=d/(tag+'.log')
 inherited=tag=='production-private-ipc'
 if inherited:
  environment=dict(os.environ if environment is None else environment);environment['KEAL_VM_TEST_FIXTURE_LEASE_FD']=str(regression_lock.fileno())
 with out.open('wb') as log:subprocess.run(list(map(str,args)),cwd=r,stdout=log,stderr=subprocess.STDOUT,check=True,timeout=timeout,env=environment,pass_fds=(regression_lock.fileno(),) if inherited else ())
 return out.read_text(errors='replace')
def digest(path):
 with path.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def member(z,name):
 with z.open(name) as f:return hashlib.file_digest(f,'sha256').hexdigest()
try:
 policy=u/'internal-role-policy';policy.mkdir(parents=True,exist_ok=True)
 run('internal-role-policy-compile',['javac','-source','8','-target','8','-classpath',sdk/'platforms/android-35/android.jar','-d',policy,r/'guest-bootstrap/src/keal/vm/guest/KealBootstrap.java',r/'tests/InternalRoleQueryPolicyTest.java',r/'tests/SettingsSelfReadPolicyTest.java',r/'tests/ExtendedRoleQueryPolicyTest.java',r/'tests/RollbackSelfReadPolicyTest.java',r/'tests/AllowlistUserReadPolicyTest.java',r/'tests/ProviderMetadataPolicyTest.java',r/'tests/ProviderUserReadPolicyTest.java',r/'tests/ProviderOnCreateReadPolicyTest.java',r/'tests/ProviderAndroidIdReadPolicyTest.java',r/'tests/ProviderEnsureSettingsReadPolicyTest.java',r/'tests/ProviderSsaidReadPolicyTest.java',r/'tests/ProviderRestrictionsPolicyTest.java',r/'tests/CoreAttributionCheckPackagePolicyTest.java',r/'tests/DropBoxAttributionPolicyTest.java',r/'tests/RoleControllerReadPolicyTest.java',r/'tests/RoleControllerServiceQueryPolicyTest.java',r/'tests/AlarmPackageFailureTest.java',r/'tests/WifiSettingsGlobalReadPolicyTest.java',r/'tests/ConnectivityResourcesPolicyTest.java',r/'tests/ConnectivityResourcesApplicationInfoPolicyTest.java',r/'tests/ConnectivityResourcesInterfaceConfigQueryPolicyTest.java',r/'tests/ConnectivityResourcesInterfaceConfigApplicationInfoPolicyTest.java'])
 run('internal-role-policy-negative',['java','-cp',policy,'keal.vm.guest.InternalRoleQueryPolicyTest'])
 result['internal_role_query_policy_362_positive_negative_cases']=True
 run('settings-self-read-policy-negative',['java','-cp',policy,'keal.vm.guest.SettingsSelfReadPolicyTest'])
 run('extended-role-policy-negative',['java','-cp',policy,'keal.vm.guest.ExtendedRoleQueryPolicyTest'])
 result['internal_user_self_read_82_positive_negative_cases_and_205_extended_role_gates']=True
 run('rollback-self-read-policy-negative',['java','-cp',policy,'keal.vm.guest.RollbackSelfReadPolicyTest'])
 result['rollback_original_PID_self_bootstrap_read_103_positive_negative_cases']=True
 run('allowlist-self-read-policy-negative',['java','-cp',policy,'keal.vm.guest.AllowlistUserReadPolicyTest'])
 result['first_boot_allowlist_PID_self_metadata_read_74_positive_negative_cases']=True
 for test in ['ProviderMetadataPolicyTest','ProviderUserReadPolicyTest','ProviderOnCreateReadPolicyTest','ProviderAndroidIdReadPolicyTest','ProviderEnsureSettingsReadPolicyTest','ProviderSsaidReadPolicyTest','ProviderRestrictionsPolicyTest','CoreAttributionCheckPackagePolicyTest','DropBoxAttributionPolicyTest','RoleControllerReadPolicyTest','RoleControllerServiceQueryPolicyTest','AlarmPackageFailureTest','WifiSettingsGlobalReadPolicyTest','ConnectivityResourcesPolicyTest','ConnectivityResourcesApplicationInfoPolicyTest','ConnectivityResourcesInterfaceConfigQueryPolicyTest','ConnectivityResourcesInterfaceConfigApplicationInfoPolicyTest']:run(test,['java','-cp',policy,'keal.vm.guest.'+test])
 result['provider_original_metadata_and_migration_read_positive_negative_policy_checks']=True
 result['alarm_original_denial_failure_only_diagnostics']=True
 result['connectivity_resources_exact_query_policy_and_context_trace_only_no_visibility_exception']=True
 result['connectivity_resources_original_getter_exact_context_scoped_filter_policy']=True
 result['connectivity_resources_interface_config_query_exact_boot120_stack_policy']=True
 result['connectivity_resources_interface_config_ApplicationInfo_exact_boot121_stack_policy']=True

 run('development-fixture-lock-negative',[sys.executable,r/'tests/diagnostic_fixture_lock_test.py'])
 result['development_diagnostic_refuses_canonical_fixture_before_compile_or_spawn']=True
 run('private-ipc-fixture-lock-negative',[sys.executable,r/'tests/private_ipc_fixture_lock_test.py'])
 result['private_IPC_refuses_foreign_fixture_owner_and_validates_inherited_canonical_lease']=True
 run('graphics-payload-policy',[sys.executable,r/'tests/graphics_payload_policy_test.py'])
 run('host-gles-real-pixels',[sys.executable,r/'tests/host_gles_regression.py'])
 result['host_GLES_real_pbuffer_shader_texture_orientation_letterbox_and_reuse_Termux_only']=True
 run('guest-apps-payload-tests',[sys.executable,r/'tests/guest_apps_payload_test.py']);result['original_additive_APKs_hashes_archive_safety_HOME_installer_SystemUI_verified']=True
 run('host-battery-snapshot-converter',[sys.executable,r/'tests/host_battery_snapshot_test.py'])
 result['production_Kotlin_host_battery_units_unknown_unsupported_conversion_fixture_tests']=True
 run('launcher-icon-tests',[sys.executable,r/'tests/launcher_icon_test.py']);result['launcher_icon_RGBA_densities_adaptive_safe_circle_and_Android13_monochrome']=True
 run('cleanup-selection-tests',[sys.executable,r/'tests/clean_diagnostics_test.py']);result['cleanup_selection_exact_duplicates_symlink_guards_and_preserved_unique_files']=True
 run('managed-artifact-retention-tests',[sys.executable,r/'tests/managed_test_artifacts_test.py']);result['managed_archive_retention_symlink_and_manifest_tests']=True
 assert apk.is_file() and baseline.is_file()
 result.update(apk=str(apk),apk_sha256=digest(apk),apk_bytes=apk.stat().st_size)
 native=integration/'production-native';native.mkdir(parents=True,exist_ok=True)
 for p in native.glob('*.so'):p.unlink()
 expected={'libkeal_vm.so','libguestdiag.so','libguestboot.so','libguestbinderbroker.so','libguestlinker.so','libguestapp_process.so','libc++.so','libnativehelper.so','libsigchain.so','libguestcomposerservice.so','libguestsurfaceflinger.so','libguestbootanimation.so','libguestsuspendservice.so','libguesthealthservice.so','libguestinstalld.so','libguestpowerservice.so','libandroidx.graphics.path.so'}
 with zipfile.ZipFile(apk) as z,zipfile.ZipFile(baseline) as old:
  assert z.testzip() is None,'corrupt APK zip member'
  assets={x for x in z.namelist() if x.startswith('assets/')};assert assets=={'assets/boot-rootfs.tar.gz','assets/boot-runtime.properties','assets/apex-supplement.tar.gz','assets/apex-runtime.properties','assets/graphics-supplement.tar.gz','assets/graphics-runtime.properties','assets/graphics-manifest.json','assets/guest-apps.tar.gz','assets/guest-apps-runtime.properties','assets/guest-apps-manifest.json'},assets
  actual={Path(x).name for x in z.namelist() if x.startswith('lib/arm64-v8a/')};assert actual==expected,actual
  assert member(z,'assets/boot-rootfs.tar.gz')==member(old,'assets/boot-rootfs.tar.gz'),'pinned guest payload changed'
  for name in ['libguestlinker.so','libguestapp_process.so','libc++.so','libnativehelper.so','libsigchain.so']:
   assert z.read('lib/arm64-v8a/'+name)==old.read('lib/arm64-v8a/'+name),'original guest ELF changed '+name
  assert z.read('lib/arm64-v8a/libguesthealthservice.so')==(r/'redroid15/fullroot/vendor/bin/hw/android.hardware.health-service.example').read_bytes(),'original guest Health ELF changed'
  for name in expected:
   file=native/name;file.write_bytes(z.read('lib/arm64-v8a/'+name));file.chmod(0o700)
 result.update(production_assets_only=True,retired_prototype_code_and_payload_excluded=True,pinned_boot_payload_unchanged=True,original_guest_ELFs_unchanged=True)
 dependencies={}
 for p in native.glob('*.so'):
  text=run('elf-'+p.name,['readelf','-d',p]);assert not any(x in text for x in ['RPATH','RUNPATH','libtermux','libandroid-support','libiconv']),p.name
  dependencies[p.name]=re.findall(r'Shared library: \[([^\]]+)\]',text)
 result['ELF_dependencies']=dependencies;result['no_Termux_private_runtime_dependency_in_APK']=True
 symbols=run('production-jni-symbols',['nm','-D','--defined-only',native/'libkeal_vm.so'])
 jni=set(re.findall(r'Java_keal_vm_GuestRuntime_\w+',symbols));assert jni=={'Java_keal_vm_GuestRuntime_'+x for x in ['nativeBootAttempt','nativeStopBootAttempt','nativeResetBootCancellation','nativeUnpackBootArchive','nativePublishNoReplace','nativeSetDisplaySurface','nativeDisplayStats','nativeCopyDisplayFrame','nativeCopyDisplayFrameDirect','nativeSwapGuestFrame']},jni
 certs=[]
 for tag,file in [('new',apk),('baseline',baseline)]:
  text=run('signature-'+tag,['java','-jar',bt/'lib/apksigner.jar','verify','--verbose','--print-certs',file]);certs.append([x for x in text.splitlines() if 'certificate SHA-256 digest:' in x])
 assert certs[0] and certs[0]==certs[1],'signing identity changed';result['signer_unchanged']=True
 run('actual-zipalign',[bt/'zipalign','-c','-P','16','4',apk]);result['actual_signed_APK_alignment_passed']=True
 badging=run('manifest',['aapt2','dump','badging',apk])
 sys.path.insert(0,str(r/'scripts'))
 from miuix_build import host_identity
 _,app_id,version,code=host_identity((r/'host-app/build.gradle').read_text())
 assert f"package: name='{app_id}'" in badging,'Wrong Android applicationId'
 assert "application-label:'Keal-Vm'" in badging,'Wrong visible application name'
 assert f"versionCode='{code}'" in badging and f"versionName='{version}'" in badging
 result['APK_version_matches_current_build_configuration']=True
 classes=u/'java';classes.mkdir(parents=True,exist_ok=True)
 stdlib=r/'.toolchain/kotlin-2.1.20/kotlin-stdlib-2.0.21.jar'
 kt=[r/'host-app/src/main/java/keal/vm'/x for x in ['BootInstaller.kt','DiagnosticBundle.kt','LogStore.kt','ClockSpecVerifier.kt']]
 run('kotlin-unit-compile',['bash',r/'scripts/kotlinc.sh','-jvm-target','21','-classpath',stdlib,'-d',classes,*kt])
 sources=[r/'tests/BootInstallerTest.java',r/'tests/RunLogPolicyTest.java',r/'tests/ClockSpecVerifierCli.java']
 unit_cp=str(classes)+':'+str(stdlib)
 run('java-unit-compile',['javac','-classpath',unit_cp,'-d',classes,*sources])
 for cls in ['BootInstallerTest','RunLogPolicyTest']:run(cls,['java','-cp',unit_cp,'keal.vm.'+cls,u])
 result.update(installer_integrity_recovery_cancellation_tests=True,current_run_export_retention_and_scope_tests=True)
 java=Path(subprocess.check_output(['java','-XshowSettings:properties','-version'],stderr=subprocess.STDOUT,text=True).split('java.home = ',1)[1].splitlines()[0].strip());md=list((java/'include').rglob('jni_md.h'))[0].parent
 cflags=['clang','-std=c11','-D_GNU_SOURCE','-O2','-Wall','-Wextra','-pthread','-I'+str(java/'include'),'-I'+str(md)]
 rust_host=u/'rust/libkeal_vm_native_host.a'
 run('rust-host-native-build',['bash',r/'scripts/build_rust_native.sh','host',rust_host])
 cflags+=['-Wl,--gc-sections']
 for src,exe in [('boot_supervisor_test.c','supervisor-test'),('boot_attempt_capture_cli.c','boot-capture-cli')]:run(exe+'-compile',[*cflags,'-DKEAL_VM_HEADLESS_DISPLAY_TEST',r/'tests'/src,r/'host-app/src/main/cpp/vm_display.c',rust_host,'-o',u/exe])
 run('supervisor',[u/'supervisor-test',u]);result['real_child_timeout_cancel_exit_status_and_inherited_fd_cleanup']=True
 run('display-transport-compile',[*cflags,r/'tests/display_transport_test.c',rust_host,'-o',u/'display-transport-test'])
 run('display-transport',[u/'display-transport-test',u]);result['authenticated_SCM_RIGHTS_CPU_display_transport_bounds_FD_cleanup_and_join_tests']=True
 run('display-snapshot-compile',[*cflags,r/'tests/display_jni_snapshot_test.c',rust_host,'-o',u/'display-snapshot-test'])
 run('display-snapshot',[u/'display-snapshot-test'])
 run('rust-display-copy-compile',[*cflags,r/'tests/rust_display_copy_test.c',rust_host,'-o',u/'rust-display-copy-test'])
 run('rust-display-copy',[u/'rust-display-copy-test'])
 result['display_snapshot_atomic_JNI_bounds_and_Rust_row_copy_tests']=True
 run('decoder-compile',[*cflags,r/'tests/boot_unpack_cli.c',r/'host-app/src/main/cpp/vm_boot_unpack.c',rust_host,sdk/'ndk/30.0.15729638/toolchains/llvm/prebuilt/linux-arm64/sysroot/usr/lib/aarch64-linux-android/libz.a','-o',u/'unpack-cli'])
 run('decoder-security',[sys.executable,r/'tests/streaming_unpack_security.py','--decoder',u/'unpack-cli','--work-dir',u/'stream-security']);result['production_streaming_decoder_security_tests']=True
 import io,tarfile,tempfile
 with tempfile.TemporaryDirectory(dir=u,prefix='unpack-stop-') as work:
  folder=Path(work);(folder/'partial').mkdir();(folder/'retry').mkdir();archive=folder/'one.tar.gz'
  with tarfile.open(archive,'w:gz',format=tarfile.USTAR_FORMAT) as z:
   entry=tarfile.TarInfo('sample');entry.size=1048576;z.addfile(entry,io.BytesIO(bytes(entry.size)))
  run('unpack-stop-compile',[*cflags,'-DKEAL_VM_HEADLESS_DISPLAY_TEST',r/'tests/boot_unpack_cancel_test.c',r/'host-app/src/main/cpp/vm_boot_unpack.c',r/'host-app/src/main/cpp/vm_display.c',rust_host,sdk/'ndk/30.0.15729638/toolchains/llvm/prebuilt/linux-arm64/sysroot/usr/lib/aarch64-linux-android/libz.a','-Wl,--wrap=gzread','-o',folder/'cancel'])
  run('unpack-stop',[folder/'cancel',archive,folder/'partial',folder/'retry'])
  assert 0<(folder/'partial/sample').stat().st_size<entry.size and (folder/'retry/sample').stat().st_size==entry.size
  result['native_stop_interrupts_streaming_decoder_and_retry_succeeds']=True
 # Keep native Unix pathname sockets below sockaddr_un's 108-byte limit.
 root=r/'diagnostics/boot-root'
 # Managed test root only; never the installed app's guest or user-data directory.
 if root.exists():shutil.rmtree(root)
 root.mkdir()
 archive=r/'host-app/src/main/assets/boot-rootfs.tar.gz'
 with zipfile.ZipFile(apk) as z:assert digest(archive)==member(z,'assets/boot-rootfs.tar.gz')
 run('actual-full-payload-streaming-unpack',[u/'unpack-cli',archive,root,'96'])
 assert (root/'boot-runtime-version.txt').read_text().strip()=='20261213-keal-vm-boot-v1'
 for relative in ['data/system/environ','data/dalvik-cache','data/resource-cache','data/local/tmp','data/misc','dev/socket']:(root/relative).mkdir(parents=True,exist_ok=True)
 result['actual_full_payload_fresh_streaming_extraction_under_96MiB_cap']=True
 apex_work=integration/'production-apex-installer'
 if apex_work.exists():
  assert apex_work.is_dir() and not apex_work.is_symlink(),'unsafe managed APEX installer fixture'
  retained=archive_installer_fixture(apex_work,d/'run-history');result['archived_previous_apex_installer_fixture']=retained['archived_fixture'];result['archived_installer_disk_retention']=retained
 run('production-apex-installer',[sys.executable,r/'tests/apex_installer_integration.py','--apk',apk,'--native-dir',native,'--guest-root',root,'--work-dir',apex_work,'--compiled-classes-dir',r/'build-manual/classes'])
 apex_install=json.loads((apex_work/'result.json').read_text());assert apex_install['returncode']==0;result['actual_signed_APK_original_guest_APEX_installer']=apex_install
 # ABI provider installation must reject a wrong libc and a late threaded mutation.
 ndk=sdk/'ndk/30.0.15729638/toolchains/llvm/prebuilt/linux-arm64';contract=u/'property-context-contract'
 run('property-context-compile',[ndk/'bin/aarch64-linux-android35-clang','-std=c11','-D_GNU_SOURCE','-O2','-pthread',r/'tests/private_property_context_contract.c',r/'host-app/src/main/cpp/guest_property_context.c','-ldl','-o',contract])
 run('property-context-host-rejection',[contract,'host-rejection'])
 config=integration/'property-context-ld.config.txt';libpaths=[str(native)]+[str(root/x.lstrip('/')) for x in (root/'system/etc/keal_vm-boot-libraries.list').read_text().splitlines() if x and not x.startswith('#')]
 config.write_text('dir.contract = '+str(u)+'\n[contract]\nnamespace.default.isolated = true\nnamespace.default.search.paths = '+':'.join(libpaths)+'\nnamespace.default.permitted.paths = '+':'.join(map(str,[root,native,u]))+'\n')
 run('property-context-guest-guards',[native/'libguestlinker.so',contract,'guest-guards'],{'PATH':'/system/bin','TZ':'UTC','LANG':'C.UTF-8','LD_CONFIG_FILE':str(config),'LD_LIBRARY_PATH':':'.join(libpaths)})
 result['wrong_host_libc_bad_header_and_late_threaded_attach_fail_closed']=True
 ipc_work=integration/'production-private-ipc'
 if ipc_work.exists():
  assert ipc_work.is_dir() and not ipc_work.is_symlink(),'unsafe managed IPC fixture'
  history=d/'run-history';history.mkdir(parents=True,exist_ok=True)
  ipc_work.rename(history/('private-ipc-'+str(time.time_ns())))
 run('production-private-ipc',[sys.executable,r/'tests/private_binder_integration.py','--apk',apk,'--guest-root',root,'--work-dir',integration/'production-private-ipc'],timeout=360)
 ipc=json.loads((integration/'production-private-ipc/result.json').read_text());assert ipc['returncode']==0;result['actual_APK_private_IPC']=ipc
 # Exact shipped shim Unix socket/abstract IPC regression on the short
 # managed root; no graphics vendor payload required or added to the APK.
 socket_work=integration/'production-unix-sockets'
 if socket_work.exists():socket_work.rename(d/'run-history'/('unix-sockets-'+str(time.time_ns())))
 run('unix-socket-probe-compile',[sdk/'ndk/30.0.15729638/toolchains/llvm/prebuilt/linux-arm64/bin/aarch64-linux-android35-clang','-std=c11','-D_GNU_SOURCE','-O2','-Wall',r/'tests/guest_unix_socket_probe.c','-ldl','-o',native/'libunixsocketprobe.so'])
 run('production-unix-sockets',[sys.executable,r/'tests/guest_graphics_integration.py','--apk',apk,'--mode','unixsocket','--guest-root',root,'--native-dir',native,'--work-dir',socket_work])
 unix_sockets=json.loads((socket_work/'result.json').read_text());assert unix_sockets['returncode']==0 and unix_sockets['exact_shipped_native_modules_verified'];result['actual_APK_real_unix_socket_path_mapping']=unix_sockets
 # The original HWC stream helpers are shipped but opt-in OFF. Verify that
 # disabled calls return explicit unsupported without opening a vendor driver.
 lifetime_work=integration/'production-stream-lifetime-disabled'
 if lifetime_work.exists():lifetime_work.rename(d/'run-history'/('stream-lifetime-disabled-'+str(time.time_ns())))
 run('stream-lifetime-probe-compile',[sdk/'ndk/30.0.15729638/toolchains/llvm/prebuilt/linux-arm64/bin/aarch64-linux-android35-clang','-std=c11','-D_GNU_SOURCE','-O2','-Wall',r/'tests/guest_redroid_lifetime_probe.c','-ldl','-o',native/'libstreamlifetimeprobe.so'])
 run('production-stream-lifetime-disabled',[sys.executable,r/'tests/guest_graphics_integration.py','--apk',apk,'--mode','stream-contract-disabled','--guest-root',root,'--native-dir',native,'--work-dir',lifetime_work])
 lifetime=json.loads((lifetime_work/'result.json').read_text());assert lifetime['returncode']==0 and lifetime['exact_shipped_native_modules_verified'];result['actual_APK_stream_helpers_disabled_contract']=lifetime
 # Experimental composer code is included in shipped guestboot, not a driver
 # payload or a published HAL. Default OFF must return before dlopen/vendor
 # workers, even on a production-only fixture that lacks graphics extras.
 composer_work=integration/'production-composer-aidl-disabled'
 if composer_work.exists():composer_work.rename(d/'run-history'/('composer-aidl-disabled-'+str(time.time_ns())))
 run('composer-aidl-disabled-probe-compile',[ndk/'bin/aarch64-linux-android35-clang','-std=c11','-D_GNU_SOURCE','-O2','-Wall','-Wextra','-I'+str(r/'host-app/src/main/cpp'),r/'tests/guest_composer_aidl_probe.c','-ldl','-lbinder_ndk','-L'+str(native),'-lguestboot','-o',native/'libcomposeraidlprobe.so'])
 run('production-composer-aidl-disabled',[sys.executable,r/'tests/guest_graphics_integration.py','--apk',apk,'--mode','composer-aidl-disabled','--guest-root',root,'--native-dir',native,'--work-dir',composer_work])
 composer=json.loads((composer_work/'result.json').read_text());assert composer['returncode']==0 and composer['exact_shipped_native_modules_verified'];result['actual_APK_experimental_composer_disabled_no_vendor_load']=composer
 transport=integration/'private-transport-contract';transport.mkdir(parents=True,exist_ok=True)
 run('private-transport-compile',[*cflags,'-I'+str(r/'host-app/src/main/cpp'),r/'tests/private_transport_contract.c','-o',transport/'transport-contract'])
 run('private-transport-ownership',[transport/'transport-contract'])
 result['private_transport_CLOEXEC_truncation_and_fd_count_cleanup']=True
 run('private-binder-leases-compile',[*cflags,'-I'+str(r/'host-app/src/main/cpp'),r/'tests/private_binder_lease_unit.c',r/'host-app/src/main/cpp/guest_property_context.c',r/'host-app/src/main/cpp/guest_property_store.c',r/'host-app/src/main/cpp/guest_property_service.c','-ldl','-o',transport/'lease-contract'])
 run('private-binder-leases-ownership',[transport/'lease-contract'])
 result['private_binder_buffer_leases_owner_weak_ack_and_worker_routing_unit_tests']=True
 run('private-binder-poll-compile',[*cflags,'-I'+str(r/'host-app/src/main/cpp'),r/'tests/private_binder_poll_unit.c',r/'host-app/src/main/cpp/guest_property_context.c',r/'host-app/src/main/cpp/guest_property_store.c',r/'host-app/src/main/cpp/guest_property_service.c','-ldl','-o',transport/'poll-contract'])
 run('private-binder-poll-readiness',[transport/'poll-contract'])
 result['private_binder_polling_thread_owned_readiness_and_nonblocking_EAGAIN_unit_tests']=True
 run('private-health-discovery-compile',[*cflags,'-I'+str(r/'host-app/src/main/cpp'),r/'tests/private_binder_health_unit.c',r/'host-app/src/main/cpp/guest_property_context.c',r/'host-app/src/main/cpp/guest_property_store.c',r/'host-app/src/main/cpp/guest_property_service.c','-ldl','-o',transport/'health-discovery'])
 health_unit=transport/('health-discovery-'+str(time.time_ns()));health_unit.mkdir()
 run('private-health-discovery',[transport/'health-discovery',health_unit])
 result['private_health_discovery_requires_exact_guest_manifest_live_matching_stable_owner_unit_test']=True
 run('private-binder-health-compile',[*cflags,r/'tests/private_binder_transport_health_unit.c',r/'host-app/src/main/cpp/guest_ashmem_compat.c','-ldl','-o',transport/'transport-health'])
 run('private-binder-health',[transport/'transport-health'])
 run('private-binder-client-buffers-compile',[*cflags,'-I'+str(r/'host-app/src/main/cpp'),r/'tests/private_binder_client_buffer_unit.c',r/'host-app/src/main/cpp/guest_ashmem_compat.c','-ldl','-o',transport/'client-buffer-contract'])
 run('private-binder-client-buffers-ownership',[transport/'client-buffer-contract'])
 result['private_binder_client_pending_buffer_TLS_FD_and_failure_lease_cleanup_unit_tests']=True
 run('composer-acquire-policy-compile',[*cflags,'-I'+str(r/'host-app/src/main/cpp'),r/'tests/guest_composer_fence_policy_unit.c','-o',transport/'composer-acquire-policy'])
 run('composer-acquire-policy',[transport/'composer-acquire-policy'])
 result['composer_acquire_policy_error_status_EINTR_and_common_deadline_unit_fixture']=True
 run('composer-present-policy-compile',[*cflags,'-I'+str(r/'host-app/src/main/cpp'),r/'tests/guest_composer_present_policy_unit.c','-o',transport/'composer-present-policy'])
 run('composer-present-policy',[transport/'composer-present-policy'])
 result['composer_present_policy_partial_failure_FD_cleanup_and_output_validation_unit_fixture']=True
 run('composer-color-policy-compile',[*cflags,'-I'+str(r/'host-app/src/main/cpp'),r/'tests/guest_composer_color_policy_unit.c','-ldl','-lm','-o',transport/'composer-color-policy'])
 run('composer-color-policy',[transport/'composer-color-policy'])
 result['composer_color_policy_software_native_attribute_API_lifecycle_and_bounded_HDR_unit_fixture']=True
 full=integration/'production-full-boot'
 # Production correctly uses O_EXCL for a new session's property area. Never
 # weaken that guard to hide a reused test fixture. Archive the old managed
 # capture directory, preserving its evidence, then create a genuinely NEW one.
 if full.exists():
  assert full.is_dir() and not full.is_symlink(),'unsafe managed full-boot fixture'
  history=d/'run-history';history.mkdir(parents=True,exist_ok=True)
  previous=history/('full-boot-'+str(time.time_ns()));full.rename(previous)
  result['archived_previous_full_boot_fixture']=str(previous)
 full.mkdir()
 report=run('actual-production-systemserver',[u/'boot-capture-cli',root,full,native],timeout=240);(full/'boot_report.txt').write_text(report)
 assert 'ANDROID_RUNTIME_NATIVE_REGISTRATION_COMPLETED=OBSERVED' in report,'real JNI registration not completed: '+report[-3500:]
 result['fresh_full_boot_fixture_preserves_production_exclusive_create_guard']=True
 assert 'full_Android_boot_verified=false' in report
 raw=(full/'boot_stderr.log').read_text(errors='replace');broker_raw=(full/'private_binder_stderr.log').read_text(errors='replace')
 assert 'KealVM_APEX_CATALOG_REGISTERED active_modules=32 factory_packages=33' in raw,'real factory APEX Binder service did not register: '+raw[-3500:]
 assert 'PRIVATE_SERVICE_REGISTER name=apexservice' in broker_raw,'apexservice was not registered with the actual private ServiceManager'
 assert 'KealVM_APEX_QUERY method=getActivePackages count=32' in raw,'original framework did not receive actual APEX records: '+raw[-3500:]
 assert 'Waited one second for apexservice' not in raw and 'waitForApexService' not in raw,'APEX dependency remains unresolved'
 result['real_factory_APEX_Binder_service_registered_and_queried']=True
 assert 'PermissionController@' in raw and 'Parse times for' in raw,'original APEX PermissionController APK was not parsed'
 count=re.search(r'Finished scanning system apps\. Time: .*?packageCount: (\d+)',raw)
 assert count and int(count.group(1))>=135,'APEX APK system scan did not reach complete pinned factory inventory'
 for role in ['installer','uninstaller','permission-controller','storage-manager','setup-wizard']:
  assert 'KealVM_INTERNAL_ROLE_VISIBILITY role='+role+' candidate=' in raw,'original constructor role unresolved: '+role
 assert 'KealVM_INTERNAL_ROLE_CLIENT_INSTALLED original_global_filter_unchanged=yes' in raw
 assert 'There must be exactly one installer; found []' not in raw and 'There must be exactly one permissions manager; found []' not in raw
 result['factory_APEX_physical_path_partition_match_and_original_135_package_scan']=True
 result['original_PMS_constructor_five_real_role_candidates_no_inventory_or_UID_override']=True
 for role in ['services-extension','permission-controller-metadata','sdk-sandbox']:
  assert 'KealVM_INTERNAL_ROLE_VISIBILITY role='+role+' candidate=' in raw,'original extended constructor role unresolved: '+role
 assert 'PRIVATE_SERVICE_REGISTER name=package ' in broker_raw and 'PRIVATE_SERVICE_REGISTER name=package_native ' in broker_raw,'original PMS did not finish construction/publish actual package services'
 assert 'KealVM_INTERNAL_USER_SELF_READ_AUTH' in raw and 'original_UID_permission_result=-1 original_AMS_PID_self_result=0' in raw
 result['original_PMS_constructor_completed_and_real_package_and_package_native_published']=True
 result['explicit_internal_user_read_uses_original_AMS_PID_self_authority_not_UID_grant']=True
 assert 'KealVM_PROVIDER_SETUP_METADATA original_PMS_selected_value=' in raw,'original SettingsProvider metadata client did not reach actual guarded read'
 assert 'KealVM_PROVIDER_METADATA_NEGATIVE original_public_direct=SecurityException nonmatching_local_client=SecurityException' in raw,'original public/foreign metadata denial not verified'
 result['original_SettingsProvider_internal_PMS_selected_metadata_and_original_public_denial_verified']=True
 if 'FATAL EXCEPTION:' in raw:
  terminal=raw.split('FATAL EXCEPTION:')[-1]
  assert not ('SettingsProvider$SettingsRegistry.migrateAllLegacySettingsIfNeededLocked' in terminal and ('UserManagerService.checkCreateUsersPermission' in terminal or 'UserManagerService.checkQueryOrCreateUsersPermission' in terminal)),'original provider migration USER METADATA check still fatal (unrelated later errors remain explicit)'
 result['original_provider_private_data_initialization_observed']='KealVM_PRIVATE_PROVIDER_DATA actual_path=' in raw
 result['original_provider_database_or_settings_success_not_inferred_from_directory_marker']=True
 assert 'PRIVATE_SERVICE_REGISTER name=settings ' in broker_raw and 'PRIVATE_SERVICE_REGISTER name=device_config ' in broker_raw,'original SettingsProvider.onCreate services did not publish'
 assert 'KealVM_PROVIDER_RESTRICTIONS_SUBSCRIBED original_public_direct=SecurityException nonmatching_local_client=SecurityException' in raw,'original UMS local listener registration with retained original/foreign denial not observed'
 assert 'original_listener_list_contains_bridge=yes' in raw,'actual original UMS callback storage not verified'
 result['original_SettingsProvider_onCreate_services_published_no_desktop_or_boot_claim']=True
 result['original_UMS_local_listener_subscription_exact_original_callback_bridge_public_denial_retained']=True




 assert 'mode=native-shared-live' in raw and 'GUEST_PROPERTY_COMMIT key=sys.system_server.start_count' in broker_raw
 assert 'GUEST_BOOT_PROP_WRITE_BLOCKED' not in raw and 'using IE access model' not in raw
 assert 'Entered the Android system server!' in raw and 'GUEST_SYSTEMSERVER_NAMESPACE' in raw
 assert 'PRIVATE_SERVICE_REGISTER name=system_server_dumper' in broker_raw
 result['production_real_shared_property_commits_verified']=True
 result['system_server_guest_native_namespace_shared_without_ELF_patches']=True
 result['actual_system_server_dumper_service_registered']=True
 assert 'GUEST_SYSTEM_SUSPEND_CLASS_ASSOCIATION kind=service descriptor_match=yes local_class=yes' in raw,'local SystemSuspend descriptor association was not exercised'
 assert 'GUEST_SYSTEM_SUSPEND_CLASS_ASSOCIATION kind=wakelock descriptor_match=yes local_class=yes' in raw,'local IWakeLock descriptor association was not exercised'
 assert 'Class descriptors \'android.system.suspend.ISystemSuspend\' match during associateClass' not in raw
 assert 'Class descriptors \'android.system.suspend.IWakeLock\' match during associateClass' not in raw
 result['local_suspend_and_wakelock_class_associations_verified_without_descriptor_collisions']=True
 assert 'PRIVATE_BINDER_UNSUPPORTED servicemanager_code=15' not in broker_raw,'getServiceDebugInfo remains unsupported'
 assert 'PRIVATE_SERVICE_DEBUG_INFO count=' in broker_raw,'live service debug information was not returned'
 result['system_server_service_debug_info_uses_real_registry_pids']=True
 assert 'GUEST_HIDL_NO_SERVICE_FD domain=hwbinder' in raw,'SystemServer did not use the explicit guest HIDL no-service endpoint'
 # The pinned framework can select its own HwNoService without transacting.
 # Do not claim a remote transaction from ProcessState initialization alone.
 result['system_server_HIDL_remote_transaction_observed']='GUEST_HIDL_NO_SERVICE_TRANSACTION' in raw
 assert ipc['HIDL_thread_owned_replies_concurrency_TLS_cleanup_and_queue_boundaries']
 assert ipc['original_guest_libhidlbase_IPCThreadState_initialization_and_thread_exit']
 assert 'Binder ioctl to obtain version failed: Inappropriate ioctl for device' not in raw,'HIDL fd still resolves to a non-Binder placeholder'
 assert 'Binder driver protocol(0) does not match user space protocol(8)' not in raw,'HIDL driver initialization still fails before service lookup'
 assert 'libhidlbase.so (android::hardware::ProcessState::ProcessState' not in raw,'HIDL ProcessState constructor still aborts'
 result['system_server_HIDL_transport_initialized_without_driver_abort']=True
 assert 'GUEST_ASHMEM_FILE_BACKEND_ACTIVE' in raw and 'Failed to create ashmem' not in raw,'shared memory still blocked'
 assert 'SystemServerInitThreadPool' in raw and 'Reading configuration...' in raw,'real startup did not pass memory initialization'
 assert 'PRIVATE_SERVICE_REGISTER name=platform_compat ' in broker_raw,'platform_compat registration absent'
 assert 'SystemServiceManager: Starting com.android.server.uri.UriGrantsManagerService' in raw,'bootstrap service startup absent'
 assert not re.search(r'java\.io\.IOException: Bad address\s+at java\.io\.FileInputStream\.available0\(',raw),'guest configuration read still fails with EFAULT'
 result['file_backed_shared_memory_and_SystemServer_bootstrap_progress_verified']=True
 result['system_server_attempt_result']=re.findall(r'^==> BOOT_ATTEMPT (\S+)',report,re.M)[-1]
 result['system_server_file_input_EFAULT_absent']=True
 result['SystemServer_start_count_write_observed']=True
 result['actual_pinned_framework_jar_sha256']=digest(root/'system/framework/framework.jar')
 result['actual_guest_process_status_captured']=(full/'boot_guest_process.status').is_file()
 run('production-private-properties',[sys.executable,r/'tests/private_property_integration.py','--native-dir',native,'--guest-root',root,'--work-dir',integration/'production-private-properties','--apk',apk])
 properties=json.loads((integration/'production-private-properties/result.json').read_text());assert properties['returncode']==0;result['actual_APK_shared_properties']=properties
 run('production-real-shared-memory',[sys.executable,r/'tests/real_shared_memory_integration.py','--native-dir',native,'--guest-root',root,'--work-dir',integration/'production-real-shared-memory','--apk',apk])
 memory=json.loads((integration/'production-real-shared-memory/result.json').read_text());assert memory['returncode']==0;result['actual_APK_real_shared_memory']=memory
 # Frozen developer-only v9 fixtures preserve the three prior semantic regressions.
 # They are NOT part of the stripped production APK and are NOT reported as new GUI features.
 core=r/'diagnostics/linker-path-20261130/packaged-root';dev=d/'developer-regression';dev.mkdir(parents=True,exist_ok=True);devnative=dev/'native';devnative.mkdir(parents=True,exist_ok=True)
 with zipfile.ZipFile(baseline) as z:
  for name in z.namelist():
   if name.startswith('lib/arm64-v8a/') and name.endswith('.so'):
    p=devnative/Path(name).name;p.write_bytes(z.read(name));p.chmod(0o700)
  dexes={}
  for kind,name in [('art','HelloGuest.dex'),('framework','FrameworkProbe.dex'),('clock','ClockProbe.dex')]:
   folder=dev/kind;folder.mkdir(parents=True,exist_ok=True);file=folder/name
   if file.exists():file.unlink()
   with file.open('wb') as f:file.chmod(0o444);f.write(z.read('assets/'+name))
   dexes[kind]=file
  (dev/'clock/clock-native-spec.properties').write_bytes(z.read('assets/clock-native-spec.properties'))
 run('developer-clock-abi',['java','-cp',unit_cp,'keal.vm.ClockSpecVerifierCli',dev/'clock/clock-native-spec.properties',core/'system/framework/framework.jar',dev/'clock/clock_spec_verification.log'])
 for kind in ['art','framework','clock']:
  run('developer-'+kind+'-compile',[*cflags,r/('tests/'+kind+'_report_integration_test.c'),'-o',dev/(kind+'-harness')])
  run('developer-'+kind,[dev/(kind+'-harness'),core,dexes[kind],devnative])
 result['unchanged_developer_only_ART_property_clock_regressions']=True
 result['returncode']=0;result['regression_suite_passed']=True
except Exception as error:result.update(returncode=1,regression_suite_passed=False,error=repr(error))
result['finished_epoch']=time.time();(d/'verification.json').write_text(json.dumps(result,indent=2));print(json.dumps(result,indent=2),flush=True)
raise SystemExit(result['returncode'])
