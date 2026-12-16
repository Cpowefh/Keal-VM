#!/usr/bin/env python3
"""Private original-EGL experiment; never treats pbuffer as Android boot.
Uses explicitly prepared developer root/native files; no host Binder or props.
"""
from pathlib import Path
import argparse,fcntl,hashlib,json,os,secrets,signal,subprocess,time,zipfile
parser=argparse.ArgumentParser();parser.add_argument('--cpu-sink-classes',type=Path);parser.add_argument('--cpu-sink-jni',type=Path);parser.add_argument('--mode',choices=['all','composer-aidl-cpu-pixels','angle','dispatcher','hardwarebuffer','surfaceflinger','contract','contract-disabled','contract-rejected','unixsocket','hwcomposer','hwcomposer-adapter','hwcomposer-frame','stream-contract','stream-contract-disabled','composer-aidl','composer-aidl-disabled','composer-aidl-frame','composer-aidl-layers','composer-aidl-remote-query','composer-aidl-remote-frame','composer-aidl-remote-death','composer-aidl-buffers','composer-aidl-remote-buffers','composer-aidl-fences','composer-aidl-remote-fences','composer-aidl-present','composer-aidl-remote-present'],default='all');parser.add_argument('--binder-trace',action='store_true');parser.add_argument('--apk',type=Path);parser.add_argument('--integrated-shim',action='store_true');parser.add_argument('--mapper-shim',action='store_true');parser.add_argument('--stream-lifetime',action='store_true');parser.add_argument('--composer-interface',action='store_true');parser.add_argument('--guest-root',type=Path,required=True);parser.add_argument('--native-dir',type=Path,required=True);parser.add_argument('--work-dir',type=Path,required=True);a=parser.parse_args()
r=Path(__file__).resolve().parents[1];root=a.guest_root.resolve();native=a.native_dir.resolve();work=a.work_dir.resolve()
lock=(root/'data/keal_vm-graphics-test.lock').open('a')
try:fcntl.flock(lock,fcntl.LOCK_EX|fcntl.LOCK_NB)
except BlockingIOError:raise SystemExit('Guest graphics fixture busy; no process started or fixture modified.')
work.mkdir(parents=True,exist_ok=False)
cpu=a.mode=='composer-aidl-cpu-pixels'
if cpu:
 if not (a.cpu_sink_classes and a.cpu_sink_jni and a.integrated_shim and a.stream_lifetime and a.composer_interface):
  parser.error('CPU pixel mode requires the isolated JNI receiver, integrated shim, stream lifetime and composer interface')
 if (root/'ipc').is_symlink() or (root/'ipc/hwcomposer.sock').is_symlink():raise SystemExit('Unsafe developer IPC fixture')
 runtime_lock=(root/'data/keal_vm-runtime.lock').open('a')
 fcntl.flock(runtime_lock,fcntl.LOCK_EX|fcntl.LOCK_NB)
elif a.composer_interface:
 overrides=root/'system/etc/keal_vm-boot-overrides.prop'
 if not overrides.is_file():raise SystemExit('Composer integration requires a dedicated guest Stream profile; no production display profile is injected.')
 profile={}
 for line in overrides.read_text().splitlines():
  item=line.strip()
  if item and not item.startswith('#') and '=' in item:
   key,value=item.split('=',1);profile[key.strip()]=value.strip()
 expected={'ro.boot.redroid_width':'64','ro.boot.redroid_height':'64','ro.boot.use_redroid_stream':'1'}
 if any(profile.get(k)!=v for k,v in expected.items()):raise SystemExit('Composer integration fixture must enable original 64x64 Redroid Stream in its private guest properties.')
 if not (root/'ipc').is_dir():raise SystemExit('Composer integration fixture lacks its private ipc directory.')
libs=[str(native)]+[str(root/x.lstrip('/')) for x in (root/'system/etc/keal_vm-boot-libraries.list').read_text().splitlines() if x and not x.startswith('#')]
libs.extend([str(root/'vendor/lib64'),str(root/'vendor/lib64/hw')]);names=['keal_vm_guest','system','com_android_art','sphal']
cfg=work/'ld.config.txt';permitted=':'.join(map(str,[root,native,work]));lines=['dir.probe = '+str(native),'[probe]','additional.namespaces = '+','.join(names),'namespace.default.isolated = true','namespace.default.visible = true','namespace.default.search.paths = '+':'.join(libs),'namespace.default.permitted.paths = '+permitted]
for n in names:lines.extend([f'namespace.{n}.isolated = true',f'namespace.{n}.visible = true',f'namespace.{n}.permitted.paths = '+permitted,f'namespace.{n}.search.paths = '+':'.join(libs),f'namespace.{n}.links = default',f'namespace.{n}.link.default.allow_all_shared_libs = true'])
cfg.write_text('\n'.join(lines)+'\n');token=secrets.token_hex(16)
env={'PATH':'/system/bin','TZ':'UTC','LANG':'en_US.UTF-8','LD_CONFIG_FILE':str(cfg),'LD_LIBRARY_PATH':':'.join(libs),'LD_PRELOAD':str(native/'libguestdiag.so')+':'+str(native/'libguestboot.so'),'KEAL_VM_GUEST_ROOT':str(root),'KEAL_VM_GUEST_ROOT_REAL':str(root),'KEAL_VM_NATIVE_DIR':str(native),'KEAL_VM_NATIVE_DIR_REAL':str(native),'KEAL_VM_NATIVE_LIB_DIR':str(native),'KEAL_VM_REQUIRE_GUEST_NAMESPACE':'1','KEAL_VM_BOOT_LOG_DIR':str(work),'KEAL_VM_BINDER_SOCKET':'keal_vm.graphics.'+str(os.getpid())+'.'+secrets.token_hex(6),'KEAL_VM_BINDER_TOKEN':token,'KEAL_VM_PROPERTY_FILE':str(work/'private-properties.area'),'ANGLE_DEFAULT_PLATFORM':'vulkan'}
for key,tail in {'ANDROID_ROOT':'system','ANDROID_ART_ROOT':'apex/com.android.art','ANDROID_RUNTIME_ROOT':'apex/com.android.runtime','ANDROID_I18N_ROOT':'apex/com.android.i18n','ANDROID_TZDATA_ROOT':'apex/com.android.tzdata','ANDROID_DATA':'data'}.items():env[key]=str(root/tail)
if a.mapper_shim:
 env['LD_PRELOAD']=str(native/'libmapperpassthrough.so')+':'+env['LD_PRELOAD']
 env['KEAL_VM_GRAPHICS_PASSTHROUGH']='1'
if a.integrated_shim:env['KEAL_VM_GRAPHICS_PASSTHROUGH']='1'
if a.stream_lifetime:env['KEAL_VM_REDROID_STREAM_LIFETIME']='1'
if a.composer_interface:env['KEAL_VM_COMPOSER_INTERFACE_TEST']='1'
if cpu:
 env.update(KEAL_VM_DISPLAY_PROFILE='redroid-cpu-stream-rgba-v2',KEAL_VM_COMPOSER_SERVICE_EXPERIMENT='1',KEAL_VM_TEST_CPU_PIXELS='1',KEAL_VM_DISPLAY_SOCKET='keal_vm.cpu.'+secrets.token_hex(10),KEAL_VM_DISPLAY_TOKEN=secrets.token_hex(16))
if a.binder_trace:env['KEAL_VM_BINDER_TRACE']='1'
apk_checks={}
if a.apk:
 with zipfile.ZipFile(a.apk) as z:
  entries=[n for n in z.namelist() if n.startswith('lib/arm64-v8a/') and n.endswith('.so')]
  assert len(entries)==17
  for n in entries:assert (native/Path(n).name).read_bytes()==z.read(n),'test native DSO differs from APK: '+n
 apk_checks={'apk_sha256':hashlib.file_digest(a.apk.open('rb'),'sha256').hexdigest(),'exact_shipped_native_modules_verified':True,'extra_graphics_drivers_scope':'private developer root only, not in APK'}
children=[];fixture_devices=[];result={'full_Android_boot_verified':False,'installed_app_device_retest_performed':False,'scope':'original guest EGL GLES Vulkan offscreen experiment, private profile, no desktop claim','guest_root':str(root),'modes':{},**apk_checks}
def launch(tag,args,e,passed=()):
 with (work/(tag+'.stdout')).open('wb') as out,(work/(tag+'.stderr')).open('wb') as err:p=subprocess.Popen(list(map(str,args)),env=e,stdout=out,stderr=err,start_new_session=True,pass_fds=passed)
 children.append(p);return p
try:
 if cpu:
  sink_env=dict(os.environ,KEAL_VM_DISPLAY_SOCKET=env['KEAL_VM_DISPLAY_SOCKET'],KEAL_VM_DISPLAY_TOKEN=env['KEAL_VM_DISPLAY_TOKEN'])
  sink=launch('receiver',['java','-cp',a.cpu_sink_classes.resolve(),'keal.vm.DisplayCpuPixelsTest',a.cpu_sink_jni.resolve(),work],sink_env)
  until=time.monotonic()+10
  while 'CPU_JNI_READY' not in (work/'receiver.stdout').read_text(errors='replace'):
   assert sink.poll() is None and time.monotonic()<until,'JNI pixel receiver startup failed'
   time.sleep(.02)
 broker_env=dict(env);broker_env.pop('LD_PRELOAD');broker=launch('broker',[native/'libguestlinker.so',native/'libguestbinderbroker.so'],broker_env);time.sleep(.3);assert broker.poll() is None
 for mode in (['angle','dispatcher'] if a.mode=='all' else [a.mode]):
  outdir=work/mode;outdir.mkdir();e=dict(env,KEAL_VM_BOOT_LOG_DIR=str(outdir));
  if mode in ['contract-disabled','stream-contract-disabled']:e.pop('KEAL_VM_GRAPHICS_PASSTHROUGH',None)
  if mode=='stream-contract-disabled':e.pop('KEAL_VM_REDROID_STREAM_LIFETIME',None)
  if mode.startswith('composer-aidl-remote-'):
   server=launch('remote-server',[native/'libguestlinker.so',native/'libcomposeraidlremoteserver.so'],e)
   until=time.monotonic()+10
   while 'GUEST_COMPOSER_REMOTE_SERVER_READY' not in (work/'remote-server.stdout').read_text(errors='replace'):
    assert server.poll() is None,'real Composer test relay server failed'
    assert time.monotonic()<until,'real Composer test relay startup timeout'
    time.sleep(.01)
   e['KEAL_VM_COMPOSER_REMOTE_TEST']='1'
   if mode=='composer-aidl-remote-death':e['KEAL_VM_COMPOSER_REMOTE_CRASH_TEST']='1'
  if mode in ['composer-aidl-buffers','composer-aidl-remote-buffers']:e['KEAL_VM_COMPOSER_LAYER_BUFFER_TEST']='1'
  if mode=='composer-aidl-layers':e['KEAL_VM_COMPOSER_LAYER_TEST']='1'
  if mode=='composer-aidl-disabled':e.pop('KEAL_VM_COMPOSER_INTERFACE_TEST',None)
  passed=()
  if mode in ['composer-aidl-fences','composer-aidl-remote-fences','composer-aidl-present','composer-aidl-remote-present']:
   # Explicit development-only kernel synchronization fixture. No host device
   # path is exposed to the guest root or sent to the remote Composer service.
   device=os.open('/dev/kgsl-3d0',os.O_RDWR|os.O_CLOEXEC);fixture_devices.append(device);passed=(device,)
   e['KEAL_VM_TEST_SYNC_DEVICE_FD']=str(device)
   if mode.endswith('-fences'):e['KEAL_VM_COMPOSER_FENCE_TEST']='1'
   else:e['KEAL_VM_COMPOSER_PRESENT_TEST']='1'
  p=launch(mode,[native/'libguestlinker.so',native/('libcomposeraidlframeprobe.so' if cpu or mode in ['composer-aidl-frame','composer-aidl-layers','composer-aidl-remote-frame','composer-aidl-buffers','composer-aidl-remote-buffers','composer-aidl-fences','composer-aidl-remote-fences','composer-aidl-present','composer-aidl-remote-present'] else 'libcomposeraidlprobe.so' if mode.startswith('composer-aidl') else 'libstreamlifetimeprobe.so' if mode.startswith('stream-contract') else 'libunixsocketprobe.so' if mode=='unixsocket' else 'libhwcstreamframeprobe.so' if mode=='hwcomposer-frame' else 'libhwcomposerprobe.so' if mode.startswith('hwcomposer') else 'libgraphicscontract.so' if mode.startswith('contract') else 'libhardwarebufferprobe.so' if mode=='hardwarebuffer' else 'libsurfaceflingerprobe.so' if mode=='surfaceflinger' else 'libgraphicsprobe.so')]+(['disabled'] if mode in ['composer-aidl-disabled','stream-contract-disabled'] else [] if mode in ['composer-aidl','composer-aidl-frame','composer-aidl-layers','composer-aidl-remote-query','composer-aidl-remote-frame','composer-aidl-remote-death','composer-aidl-buffers','composer-aidl-remote-buffers','composer-aidl-fences','composer-aidl-remote-fences','composer-aidl-present','composer-aidl-remote-present'] else [] if mode=='stream-contract' else ['adapter'] if mode=='hwcomposer-adapter' else ['rejected'] if mode=='contract-rejected' else ['disabled'] if mode=='contract-disabled' else [] if mode in ['unixsocket','hwcomposer','contract'] else [] if mode in ['hardwarebuffer','surfaceflinger','contract','contract-disabled','contract-rejected','unixsocket','hwcomposer','hwcomposer-adapter','hwcomposer-frame','stream-contract','stream-contract-disabled','composer-aidl','composer-aidl-disabled'] else [mode]),e,passed)
  timed_out=False
  try:p.wait(timeout=40)
  except subprocess.TimeoutExpired:timed_out=True;os.killpg(p.pid,signal.SIGKILL);p.wait(timeout=5)
  stdout=(work/(mode+'.stdout')).read_text(errors='replace');stderr=(work/(mode+'.stderr')).read_text(errors='replace')
  if cpu and p.returncode==0:
   sink_result=sink.wait(timeout=10)
   assert sink_result==0 and 'CPU_JNI_EXACT_PIXELS_OK' in (work/'receiver.stdout').read_text(),'JNI exact pixels not verified'
   assert 'GUEST_COMPOSER_CPU_PRESENT_OK' in stdout and 'GUEST_COMPOSER_CPU_CLOSE_OK' in stdout
   assert 'GUEST_COMPOSER_CPU_STREAM_CLOSED reader_joined=yes' in stderr and 'original_stream_fd_verified=1' in stderr
   assert 'GUEST_REDROID_STREAM_WORKER_JOINED' in stderr and 'HOST_DISPLAY_CLOSED received=8 Surface_posts=0 rejected=0' in (work/'display_bridge.log').read_text()
   assert 'GUEST_COMPOSER_BACKEND_CLOSED' in stderr and 'GUEST_COMPOSER_STREAM_FRAME_MISMATCH' not in stderr
   result['original_stream_to_direct_JNI_pixels_verified']=True
  if not cpu and mode.startswith('composer-aidl-') and mode.endswith(('-frame','-layers','-buffers','-fences','-present')) and p.returncode==0:
   assert 'GUEST_COMPOSER_AIDL_FRAME_OK' in stdout
   backend_stderr=(work/'remote-server.stderr').read_text(errors='replace') if mode.startswith('composer-aidl-remote-') else stderr
   assert 'Validate was called more than once' not in backend_stderr,'invalid HWC1 validation cycle'
   assert 'GUEST_COMPOSER_LAYER_SLOTS_OK' in stdout and 'GUEST_COMPOSER_SURFACEFLINGER_VALIDATE_OK' in stdout
   assert 'GUEST_HWC_STREAM_FRESH_CONSUMER_PIXEL_OK' in stdout and 'GUEST_COMPOSER_COMMAND_NEGATIVE_OK' in stdout
   if mode.endswith('-buffers'):assert 'GUEST_COMPOSER_LAST_LAYER_SLOT_OK' in stdout
   if mode.endswith('-layers'):assert 'present_or_validate=original_reader_validated' in stdout
  remote_closed=False
  if mode.startswith('composer-aidl-remote-') and p.returncode==0:
   assert server.wait(timeout=10)==0,'actual remote backend failed to close'
   remote_closed='GUEST_COMPOSER_REMOTE_SERVER_CLOSED' in (work/'remote-server.stdout').read_text(errors='replace')
   assert remote_closed,'real remote backend lifecycle proof missing'
   assert 'GUEST_BINDER_TEMPORARY_REMOTE_LIFETIME_OK' in stdout,'temporary Binder lifetime proof missing'
   expected='GUEST_COMPOSER_REMOTE_FRAME_OK' if mode.endswith(('-frame','-buffers','-fences','-present')) else 'GUEST_COMPOSER_REMOTE_PROCESS_EXIT_OK' if mode.endswith('-death') else 'GUEST_COMPOSER_REMOTE_QUERY_OK'
   assert expected in stdout,'remote mode-specific proof absent'
  if p.returncode==0 and mode=='composer-aidl-remote-death':assert 'GUEST_COMPOSER_REMOTE_PROCESS_EXIT_OK' in stdout and 'GUEST_PROVENANCE phase=start' in stderr and 'outside=0' in stderr
  if p.returncode==0 and mode!='composer-aidl-remote-death':
   assert 'GUEST_PROVENANCE phase=exit' in stderr and 'outside=0' in stderr and 'GUEST_DIAG_FATAL' not in stderr,'guest provenance proof absent'
  if mode in ['angle','dispatcher'] and p.returncode==0:
   assert 'GUEST_EGLIMAGE_REAL_AHB_SHADER_OK' in stdout,'GPU to real native buffer draw missing'
   assert (outdir/'shader-frame.rgba').stat().st_size==64*64*4
  if mode=='composer-aidl-layers' and p.returncode==0:assert 'GUEST_COMPOSER_LAYER_COMMANDS_OK' in stdout and 'GUEST_COMPOSER_AIDL_FRAME_OK' in stdout,'layer contract or real frame proof absent'
  if mode in ['composer-aidl-buffers','composer-aidl-remote-buffers'] and p.returncode==0:assert 'GUEST_COMPOSER_LAYER_BUFFER_COMMANDS_OK' in stdout and 'GUEST_COMPOSER_AIDL_FRAME_OK' in stdout,'real layer buffer/frame proof absent'
  if mode in ['composer-aidl-fences','composer-aidl-remote-fences'] and p.returncode==0:assert 'GUEST_COMPOSER_REAL_ACQUIRE_FENCE_OK' in stdout and 'GUEST_COMPOSER_FENCED_PIXEL_PRODUCER_OK' in stdout and 'GUEST_HWC_STREAM_FRESH_CONSUMER_PIXEL_OK' in stdout and 'GUEST_COMPOSER_AIDL_FRAME_OK' in stdout,'real kernel fence/late-pixel/frame proof absent'
  if mode in ['composer-aidl-present','composer-aidl-remote-present'] and p.returncode==0:assert 'GUEST_COMPOSER_PRESENT_CODEC_FIXTURE_OK' in stdout and 'GUEST_COMPOSER_PRESENT_RESULTS_OK' in stdout and 'GUEST_COMPOSER_AIDL_FRAME_OK' in stdout,'real present result or explicit codec fixture proof absent'
  if mode in ['composer-aidl','composer-aidl-remote-query','composer-aidl-remote-death'] and p.returncode==0:assert 'GUEST_COMPOSER_ORIGINAL_COLOR_PROXY_OK' in stdout and 'GUEST_COMPOSER_COLOR_API_CORRECTION_OK' in stdout,'original-proxy color/HDR correction proof absent'
  if p.returncode==0 and 'GUEST_COMPOSER_AIDL_FRAME_OK' in stdout:assert 'GUEST_COMPOSER_NATIVE_COLOR_FRAME_OK' in stdout,'actual native color operation before real shader/pixel proof absent'
  if mode=='contract-rejected':assert 'GUEST_GRAPHICS_PASSTHROUGH_REJECTED' in stderr and 'GUEST_GRAPHICS_ORIGINAL_PASSTHROUGH_READY' not in stderr
  result['modes'][mode]={'returncode':p.returncode,'timeout':timed_out,'stdout':stdout,'stderr_tail':stderr[-12000:],'shader_readback_verified':p.returncode==0 and 'GUEST_EGL_GLES_SHADER_READBACK_OK' in stdout,'hardwarebuffer_cross_process_verified':p.returncode==0 and 'GUEST_AHB_REAL_CROSS_PROCESS_OK' in stdout,'ABI_contract_verified':p.returncode==0 and 'GUEST_GRAPHICS_ABI_CONTRACT_OK' in stdout,'unix_socket_mapping_verified':p.returncode==0 and 'GUEST_UNIX_SOCKET_MAPPING_OK' in stdout,'composer_AIDL_partial_contract_verified':p.returncode==0 and ('GUEST_COMPOSER_AIDL_CONTRACT_OK' in stdout or 'GUEST_COMPOSER_REMOTE_QUERY_OK' in stdout),'composer_cross_process_service_test_verified':p.returncode==0 and remote_closed and ('GUEST_COMPOSER_REMOTE_QUERY_OK' in stdout or 'GUEST_COMPOSER_REMOTE_FRAME_OK' in stdout or 'GUEST_COMPOSER_REMOTE_PROCESS_EXIT_OK' in stdout),'composer_AIDL_restricted_frame_verified':p.returncode==0 and 'GUEST_COMPOSER_AIDL_FRAME_OK' in stdout,'composer_native_color_frame_verified':p.returncode==0 and 'GUEST_COMPOSER_NATIVE_COLOR_FRAME_OK' in stdout,'composer_color_HDR_original_proxy_verified':p.returncode==0 and 'GUEST_COMPOSER_ORIGINAL_COLOR_PROXY_OK' in stdout and 'GUEST_COMPOSER_COLOR_API_CORRECTION_OK' in stdout,'composer_real_HWC_present_results_verified':p.returncode==0 and 'GUEST_COMPOSER_PRESENT_RESULTS_OK' in stdout,'composer_present_codec_fixture_verified':p.returncode==0 and 'GUEST_COMPOSER_PRESENT_CODEC_FIXTURE_OK' in stdout,'composer_layer_buffer_commands_verified':p.returncode==0 and 'GUEST_COMPOSER_LAYER_BUFFER_COMMANDS_OK' in stdout,'composer_real_sync_file_acquire_verified':p.returncode==0 and 'GUEST_COMPOSER_REAL_ACQUIRE_FENCE_OK' in stdout and 'GUEST_COMPOSER_FENCED_PIXEL_PRODUCER_OK' in stdout and 'GUEST_HWC_STREAM_FRESH_CONSUMER_PIXEL_OK' in stdout,'composer_AIDL_layer_metadata_verified':p.returncode==0 and 'GUEST_COMPOSER_LAYER_COMMANDS_OK' in stdout,'stream_lifetime_contract_verified':p.returncode==0 and 'GUEST_REDROID_LIFETIME_CONTRACT_OK' in stdout,'real_hwc_shader_stream_present_verified':p.returncode==0 and 'GUEST_HWC_REAL_SHADER_STREAM_PRESENT_OK' in stdout,'original_hwc_query_vsync_close_verified':p.returncode==0 and 'ORIGINAL_HWC_QUERY_VSYNC_OK' in stdout and 'ORIGINAL_HWC_CLOSE result=0' in stdout}
 result['returncode']=0 if all(x['shader_readback_verified'] or x['hardwarebuffer_cross_process_verified'] or x['ABI_contract_verified'] or x['unix_socket_mapping_verified'] or x['original_hwc_query_vsync_close_verified'] or x['real_hwc_shader_stream_present_verified'] or x['stream_lifetime_contract_verified'] or x['composer_AIDL_partial_contract_verified'] or x['composer_AIDL_restricted_frame_verified'] or x['composer_cross_process_service_test_verified'] for x in result['modes'].values()) else 1
except Exception as error:result.update(returncode=1,error=repr(error))
finally:
 for p in reversed(children):
  if p.poll() is None:os.killpg(p.pid,signal.SIGKILL);p.wait(timeout=5)
 for device in fixture_devices:os.close(device)
(work/'result.json').write_text(json.dumps(result,indent=2));print(json.dumps({**{k:v for k,v in result.items() if k!='modes'},'modes':{k:{a:b for a,b in v.items() if a!='stderr_tail'} for k,v in result.get('modes',{}).items()}},indent=2),flush=True);raise SystemExit(result['returncode'])
