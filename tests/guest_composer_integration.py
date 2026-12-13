#!/usr/bin/env python3
"""Exact-APK experimental Composer component tests; never publishes a HAL.
Requires explicit existing private graphics fixture; does not add driver payload
or change App startup. Production ELF bytes come exclusively from supplied APK.
"""
from pathlib import Path
import argparse,hashlib,json,os,subprocess,sys,time,zipfile
p=argparse.ArgumentParser();p.add_argument('--apk',type=Path,required=True);p.add_argument('--guest-root',type=Path,required=True);p.add_argument('--work-dir',type=Path,required=True);a=p.parse_args()
r=Path(__file__).resolve().parents[1];apk=a.apk.resolve();root=a.guest_root.resolve();work=a.work_dir.resolve()
if not (root/'vendor/lib64/hw/hwcomposer.redroid.so').is_file():raise SystemExit('Explicit developer graphics fixture absent; no changes made.')
work.mkdir(parents=True,exist_ok=False);native=work/'native';native.mkdir()
result={'started_epoch':time.time(),'apk_sha256':hashlib.file_digest(apk.open('rb'),'sha256').hexdigest(),'full_Android_boot_verified':False,'installed_app_device_retest_performed':False,'SurfaceFlinger_driven':False,'host_display_connected':False,'vendor_payload_scope':'existing developer fixture only; not in APK','production_composer_opt_in_enabled':False,'component_tests':{}}
try:
 with zipfile.ZipFile(apk) as z:
  entries=[x for x in z.namelist() if x.startswith('lib/arm64-v8a/') and x.endswith('.so')];assert len(entries)==17
  for name in entries:
   file=native/Path(name).name;file.write_bytes(z.read(name));file.chmod(0o700)
 cc=r/'.toolchain/android-sdk/ndk/30.0.15729638/toolchains/llvm/prebuilt/linux-arm64/bin/aarch64-linux-android35-clang'
 sources=[('guest_composer_aidl_probe','composeraidlprobe'),('guest_composer_aidl_frame_probe','composeraidlframeprobe'),('guest_composer_remote_server','composeraidlremoteserver')]
 for source,binary in sources:
  with (work/(source+'-compile.log')).open('wb') as log:subprocess.run([str(cc),'-std=c11','-D_GNU_SOURCE','-O2','-Wall','-Wextra','-I'+str(r/'host-app/src/main/cpp'),str(r/'tests'/ (source+'.c')),'-ldl','-lbinder_ndk','-L'+str(native),'-lguestboot','-o',str(native/('lib'+binary+'.so'))],cwd=r,stdout=log,stderr=subprocess.STDOUT,check=True,timeout=60)
 headers=cc.parents[1]/'sysroot/usr/include/c++/v1'
 with (work/'guest_composer_color_proxy-compile.log').open('wb') as log:subprocess.run([str(cc),'-std=c++17','-fno-exceptions','-fno-rtti','-fPIC','-shared','-O2','-Wall','-Wextra','-I'+str(headers),str(r/'tests/guest_composer_color_proxy.cpp'),str(root/'system/lib64/libc++.so'),'-lbinder_ndk','-ldl','-o',str(native/'libcolorproxy.so')],cwd=r,stdout=log,stderr=subprocess.STDOUT,check=True,timeout=60)
 helper_dynamic=subprocess.check_output(['readelf','-d',str(native/'libcolorproxy.so')],text=True,timeout=10);assert 'Shared library: [libc++.so]' in helper_dynamic and 'libc++_shared.so' not in helper_dynamic and 'RUNPATH' not in helper_dynamic and 'RPATH' not in helper_dynamic
 result['color_proxy_helper_original_system_libcxx_link_verified']=True
 for mode in ['composer-aidl-disabled','composer-aidl','composer-aidl-frame','composer-aidl-layers','composer-aidl-remote-query','composer-aidl-remote-frame','composer-aidl-remote-death','composer-aidl-buffers','composer-aidl-remote-buffers','composer-aidl-fences','composer-aidl-remote-fences','composer-aidl-present','composer-aidl-remote-present']:
  folder=work/mode
  with (work/(mode+'.log')).open('wb') as log:subprocess.run([sys.executable,str(r/'tests/guest_graphics_integration.py'),'--apk',str(apk),'--integrated-shim','--stream-lifetime','--composer-interface','--mode',mode,'--guest-root',str(root),'--native-dir',str(native),'--work-dir',str(folder)],cwd=r,stdout=log,stderr=subprocess.STDOUT,check=True,timeout=70)
  check=json.loads((folder/'result.json').read_text());assert check['returncode']==0 and check['exact_shipped_native_modules_verified'];assert check['apk_sha256']==result['apk_sha256'];result['component_tests'][mode]=check
  if mode in ['composer-aidl','composer-aidl-remote-query','composer-aidl-remote-death']:assert check['modes'][mode]['composer_color_HDR_original_proxy_verified']
  if mode.startswith('composer-aidl-remote-'):assert check['modes'][mode]['composer_cross_process_service_test_verified']
  if mode in ['composer-aidl-buffers','composer-aidl-remote-buffers']:assert check['modes'][mode]['composer_layer_buffer_commands_verified'] and check['modes'][mode]['composer_AIDL_restricted_frame_verified']
  if mode in ['composer-aidl-fences','composer-aidl-remote-fences']:assert check['modes'][mode]['composer_real_sync_file_acquire_verified'] and check['modes'][mode]['composer_AIDL_restricted_frame_verified']
  if mode in ['composer-aidl-present','composer-aidl-remote-present']:assert check['modes'][mode]['composer_present_codec_fixture_verified'] and check['modes'][mode]['composer_real_HWC_present_results_verified'] and check['modes'][mode]['composer_AIDL_restricted_frame_verified']
  if check['modes'][mode]['composer_AIDL_restricted_frame_verified']:assert check['modes'][mode]['composer_real_HWC_present_results_verified'] and check['modes'][mode]['composer_native_color_frame_verified']
  if mode=='composer-aidl-layers':assert check['modes'][mode]['composer_AIDL_layer_metadata_verified'] and check['modes'][mode]['composer_AIDL_restricted_frame_verified']
 result['returncode']=0;result['exact_shipped_backend_components_verified']=True
except Exception as e:result.update(returncode=1,error=repr(e))
result['finished_epoch']=time.time();(work/'result.json').write_text(json.dumps(result,indent=2));print(json.dumps({k:v for k,v in result.items() if k!='component_tests'},indent=2));raise SystemExit(result['returncode'])
