#!/usr/bin/env python3
"""Package byte-identical original graphics ELFs, no root duplication or ELF edits.
Only a small additive archive; base archive and APEX archive are left untouched.
"""
from pathlib import Path
import hashlib,json,subprocess,re,tarfile,io,gzip
from package_boot import source
r=Path(__file__).resolve().parents[1];image=r/'redroid15/fullroot';assets=r/'host-app/src/main/assets'
starts=['vendor/bin/hw/android.hardware.power-service.example','vendor/bin/hw/android.hardware.health-service.example','system/bin/surfaceflinger','system/bin/bootanimation','vendor/lib64/hw/hwcomposer.redroid.so','vendor/lib64/libhwc2on1adapter.so','vendor/lib64/libc++_shared.so','vendor/lib64/hw/gralloc.redroid.so','vendor/lib64/hw/vulkan.pastel.so','vendor/lib64/hw/android.hardware.graphics.mapper@2.0-impl-2.1.so','vendor/lib64/hw/android.hardware.graphics.allocator@2.0-impl.so','system/lib64/libEGL_angle.so','system/lib64/libGLESv1_CM_angle.so','system/lib64/libGLESv2_angle.so']
# Use the same default namespace search order as the working original-image profile.
search=[image/p.lstrip('/') for p in (r/'tools/graphics-library-paths.list').read_text().splitlines() if p and not p.startswith('#')]+[image/'vendor/lib64',image/'vendor/lib64/hw']
known=set();queue=list(starts)
while queue:
 p=queue.pop()
 if p in known:continue
 f=source(p);p=str(f.relative_to(image))
 if not f.is_file():raise RuntimeError('Original graphics file absent: '+p)
 known.add(p)
 text=subprocess.check_output(['readelf','-d',str(f)],text=True)
 for dep in re.findall(r'Shared library: \[([^\]]+)\]',text):
  found=next((source(str((d/dep).relative_to(image))) for d in search if source(str((d/dep).relative_to(image))).is_file()),None)
  if found is None:raise RuntimeError('Missing original dependency: '+dep+' from '+p)
  q=str(found.relative_to(image))
  if q not in known:queue.append(q)
known.add('vendor/etc/vintf/manifest/android.hardware.health-service.example.xml')
known.add('vendor/etc/vintf/manifest/power-default.xml')
# Existing files are included in the manifest and rehashed on-device, not silently trusted.
# Archive only files missing from both immutable base archives.
base={}
for archive in ['boot-rootfs.tar.gz','apex-supplement.tar.gz']:
 with tarfile.open(assets/archive,'r:gz') as t:
  for m in t:
   if m.isfile():base[m.name.removeprefix('./')]=m.size
manifest={'schema':1,'version':'20261206-graphics-v1','scope':'original CPU Redroid/SwiftShader fixed RGBA display; no hardware acceleration claim','files':[]}
add=[]
for p in sorted(known):
 f=source(p);assert f==image/p and not f.is_symlink(),p;data=f.read_bytes();digest=hashlib.sha256(data).hexdigest()
 manifest['files'].append({'path':p,'bytes':len(data),'sha256':digest})
 if p not in base:add.append(p)
encoded=(json.dumps(manifest,indent=2)+'\n').encode();(assets/'graphics-manifest.json').write_bytes(encoded)
target=assets/'graphics-supplement.tar.gz'
with target.open('wb') as raw,gzip.GzipFile(filename='',mode='wb',fileobj=raw,mtime=0) as gz,tarfile.open(fileobj=gz,mode='w|',format=tarfile.USTAR_FORMAT) as t:
 for p in add:
  data=(image/p).read_bytes();m=tarfile.TarInfo(p);m.size=len(data);m.mode=0o500 if p.startswith('system/bin/') else 0o400;m.mtime=0;m.uid=m.gid=0;t.addfile(m,io.BytesIO(data))
props={'version':manifest['version'],'archive.sha256':hashlib.sha256(target.read_bytes()).hexdigest(),'archive.bytes':str(target.stat().st_size),'unpacked.bytes':str(sum((image/p).stat().st_size for p in add)),'manifest.sha256':hashlib.sha256(encoded).hexdigest(),'files.count':str(len(known))}
(assets/'graphics-runtime.properties').write_text(''.join(k+'='+v+'\n' for k,v in props.items()))
print(json.dumps({'archive':str(target),'added_files':add,'verified_total_files':len(known),**props},indent=2))
