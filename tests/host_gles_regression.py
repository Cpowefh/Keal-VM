#!/usr/bin/env python3
"""Real host EGL probes. Termux UID only; no guest GPU acceleration claim."""
from pathlib import Path
import json,re,subprocess,time
R=Path(__file__).resolve().parents[1];D=R/'diagnostics/review-20261212-v51-graphics';D.mkdir(parents=True,exist_ok=True)
CC=R/'.toolchain/android-sdk/ndk/30.0.15729638/toolchains/llvm/prebuilt/linux-arm64/bin/aarch64-linux-android35-clang'
s=(R/'host-app/src/main/java/keal/vm/GuestGlesView.kt').read_text()
shaders=re.findall(r'shader\(GLES20.GL_(VERTEX|FRAGMENT)_SHADER,"([^"]+)"\)',s)
assert len(shaders)==2
vertices=re.search(r'put\(floatArrayOf\((.*?)\)\)',s).group(1)
vertices=re.sub(r'(?<![\w.])(\d+)f',r'\1.0f',vertices)
fixture=''.join('static const char *production_'+kind.lower()+'_shader='+json.dumps(src)+';\n' for kind,src in shaders)
fixture+='static const float production_vertices[]={'+vertices+'};\n'
(D/'host_gles_shader_fixture.inc').write_text(fixture)
result={'environment':'Termux development UID, NOT App UID acceptance','guest_GPU_acceleration_verified':False,'desktop_verified':False}
try:
 for tag,source in [('host-gles-probe','host_system_gles_probe.c'),('host-gles-texture-probe','host_gles_texture_probe.c')]:
  subprocess.run([str(CC),'-std=c11','-D_GNU_SOURCE','-O2','-Wall','-Wextra','-I'+str(D),str(R/'tests'/source),'-lEGL','-lGLESv2','-o',str(D/tag)],check=True,cwd=R)
  p=subprocess.run([str(D/tag)],check=True,capture_output=True,text=True,timeout=90,cwd=R)
  (D/(tag+'-latest.log')).write_text(p.stdout+p.stderr);print(p.stdout,flush=True);result[tag]=p.stdout
 result['success']=True
except BaseException as e:result.update(success=False,error=repr(e));raise
finally:(D/'host-gles-result.json').write_text(json.dumps(result,indent=2))
