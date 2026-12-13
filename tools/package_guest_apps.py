#!/usr/bin/env python3
"""Deterministic additive original APK payload; never rewrites the pinned base.
No installed-package database, UID assignment, ART compilation or success marker
is generated. Original PackageManager must parse these real signed APKs itself.
"""
from pathlib import Path
import gzip,hashlib,io,json,tarfile,os
from package_boot import source
ROOT=Path(__file__).resolve().parents[1];IMAGE=ROOT/'redroid15/fullroot';ASSETS=ROOT/'host-app/src/main/assets'
PREFIXES=('system/app/','system/priv-app/','system/product/app/','system/product/priv-app/','system/system_ext/app/','system/system_ext/priv-app/','vendor/app/','apex/com.android.permission/priv-app/')
def main():
 files=[]
 for path in sorted(IMAGE.rglob('*.apk')):
  relative=path.relative_to(IMAGE).as_posix()
  if not relative.startswith(PREFIXES) or '/webview/' in relative:continue
  actual=source(relative)
  if actual!=path or path.is_symlink() or not path.is_file():raise ValueError('Unsafe original APK '+relative)
  data=path.read_bytes();files.append({'path':relative,'bytes':len(data),'sha256':hashlib.sha256(data).hexdigest()})
 required=['system/priv-app/PackageInstaller/PackageInstaller.apk','system/system_ext/priv-app/Launcher3QuickStep/Launcher3QuickStep.apk','system/system_ext/priv-app/SystemUI/SystemUI.apk']
 assert all(p in {x['path'] for x in files} for p in required) and len(files)<512
 manifest={'schema':1,'version':'20261206-guest-apps-v1','scope':'original immutable APK files only; original PMS parsing required; no installed/ready claims; WebView omitted','files':files}
 encoded=(json.dumps(manifest,indent=2)+'\n').encode();archive=ASSETS/'guest-apps.tar.gz';tmp=archive.with_suffix('.tmp')
 with tmp.open('wb') as raw,gzip.GzipFile(filename='',fileobj=raw,mode='wb',compresslevel=3,mtime=0) as gz,tarfile.open(fileobj=gz,mode='w|',format=tarfile.USTAR_FORMAT) as tar:
  for item in files:
   data=(IMAGE/item['path']).read_bytes();info=tarfile.TarInfo(item['path']);info.size=len(data);info.mode=0o400;info.mtime=0;info.uid=info.gid=0;tar.addfile(info,io.BytesIO(data))
 os.replace(tmp,archive);(ASSETS/'guest-apps-manifest.json').write_bytes(encoded)
 props={'version':manifest['version'],'archive.sha256':hashlib.file_digest(archive.open('rb'),'sha256').hexdigest(),'archive.bytes':str(archive.stat().st_size),'unpacked.bytes':str(sum(x['bytes'] for x in files)),'manifest.sha256':hashlib.sha256(encoded).hexdigest(),'files.count':str(len(files))}
 (ASSETS/'guest-apps-runtime.properties').write_text(''.join(k+'='+v+'\n' for k,v in props.items()));print(json.dumps(props,indent=2))
if __name__=='__main__':main()
