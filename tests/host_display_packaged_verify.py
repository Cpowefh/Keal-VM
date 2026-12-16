#!/usr/bin/env python3
"""Exact signed APK display-path static linkage check; NOT App/GPU execution."""
from pathlib import Path
import argparse,hashlib,json,subprocess,zipfile
R=Path(__file__).resolve().parents[1]
p=argparse.ArgumentParser();p.add_argument('--work-dir',type=Path,default=R/'diagnostics/review-20261212-v51-graphics');a=p.parse_args()
D=a.work_dir.resolve();D.mkdir(parents=True,exist_ok=True);APK=R/'build-manual/Keal-VM-signed.apk';W=D/'exact-display-apk';W.mkdir(exist_ok=True)
result={'scope':'exact signed APK static DEX/ELF linkage, not App UID/GPU runtime acceptance','guest_GPU_acceleration_verified':False,'desktop_verified':False}
try:
 with zipfile.ZipFile(APK) as z:
  dex=[]
  for name in z.namelist():
   if name.startswith('classes') and name.endswith('.dex') and '/' not in name:
    data=z.read(name)
    if b'Lkeal/vm/' in data:
     (W/name).write_bytes(data);dex.append(str(W/name))
  assert dex
  (W/'libkeal_vm.so').write_bytes(z.read('lib/arm64-v8a/libkeal_vm.so'))
 result['apk_sha256']=hashlib.file_digest(APK.open('rb'),'sha256').hexdigest()
 symbols=subprocess.check_output(['nm','-D','--defined-only',str(W/'libkeal_vm.so')],text=True)
 assert ' T Java_keal_vm_GuestRuntime_nativeCopyDisplayFrameDirect\n' in symbols
 wanted=['GuestGlesView$Painter','GuestGlesView','MainActivity','GuestDisplay','RunController','GraphicsInstaller','GraphicsPayloadPolicy']
 sections={name:[] for name in wanted};active=None
 p=subprocess.Popen([str(R/'.toolchain/android-sdk/build-tools/35.0.0/dexdump'),'-d',*dex],stdout=subprocess.PIPE,text=True,errors='replace')
 for line in p.stdout:
  if line.startswith('Class #'):active=None
  if 'Class descriptor' in line:
   active=next((name for name in wanted if "'Lkeal/vm/"+name+";'" in line),None)
  if active:sections[active].append(line)
 assert p.wait()==0
 text={name:''.join(lines) for name,lines in sections.items()}
 assert all(text.values())
 painter=text['GuestGlesView$Painter'];assert 'copyGraphicsFrameDirect:' in painter and 'copyGraphicsFrame:(' not in painter
 for method in ['glTexImage2D','glTexSubImage2D','glDrawArrays']:assert method in painter
 assert 'Ljava/nio/ByteBuffer;.allocateDirect:' in painter and 'Ljava/nio/ByteBuffer;.put:([B' not in painter
 assert 'Lkeal/vm/RunController;.copyGraphicsFrameDirect:' in text['GuestDisplay']
 assert 'Lkeal/vm/RunController;.swapGuestFrame:' in painter
 assert 'Lkeal/vm/GuestRuntime;.nativeSwapGuestFrame:' in text['RunController']
 assert ' T Java_keal_vm_GuestRuntime_nativeSwapGuestFrame\n' in symbols
 assert 'eglSwapBuffers' in subprocess.check_output(['nm','-D',str(W/'libkeal_vm.so')],text=True)
 assert 'Lkeal/vm/GuestGlesView;.requestRender:' in text['GuestDisplay']
 assert 'Landroid/view/Choreographer;.postFrameCallback:' in text['GuestDisplay']
 assert 'Lkeal/vm/GuestRuntime;.nativeCopyDisplayFrameDirect:' in text['RunController']
 assert 'Lkeal/vm/GraphicsPayloadPolicy;.permits:' in text['GraphicsInstaller']
 assert 'vendor/bin/hw/android.hardware.power-service.example' in text['GraphicsPayloadPolicy']
 assert 'vendor/etc/vintf/manifest/power-default.xml' in text['GraphicsPayloadPolicy']
 (W/'selected-production.dexdump.txt').write_text('\n'.join(text.values()))
 result.update(success=True,direct_JNI_ELF_export=True,renderer_uses_direct_snapshot_no_ByteArray_put=True,texture_reuse_and_draw_calls=True,Choreographer_frame_callback_connected=True,graphics_installer_calls_exact_Power_path_policy=True)
except BaseException as e:result.update(success=False,error=repr(e));raise
finally:(D/'exact-display-packaged-result.json').write_text(json.dumps(result,indent=2))
print(json.dumps(result,indent=2))
