#!/usr/bin/env python3
"""Create/verify a deterministic source-only archive; never overwrites output."""
from pathlib import Path
import argparse,gzip,hashlib,json,os,subprocess,sys,tarfile
from audit_source import R,source_files
MANIFEST='SOURCE_MANIFEST.sha256'
def files():
 return [(p,str(rel)) for p,rel in source_files() if p.is_file() and str(rel)!=MANIFEST]
def expected():return ''.join(hashlib.sha256(p.read_bytes()).hexdigest()+'  '+rel+'\n' for p,rel in files())
def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--write-manifest',action='store_true');p.add_argument('--verify',action='store_true');p.add_argument('--output',type=Path);a=p.parse_args()
 if not (a.write_manifest or a.verify or a.output):p.error('choose --write-manifest, --verify or --output')
 subprocess.run([sys.executable,str(R/'tools/audit_source.py')],check=True,env=dict(os.environ,PYTHONDONTWRITEBYTECODE='1'))
 text=expected();m=R/MANIFEST
 if a.write_manifest:m.write_text(text)
 if not m.is_file() or m.read_text()!=text:raise SystemExit('Source manifest missing/stale; use --write-manifest after reviewing changes.')
 if a.output:
  out=a.output.expanduser().resolve()
  if out.is_relative_to(R):raise SystemExit('Archive must be outside the source tree.')
  # O_EXCL prevents overwriting a prior delivery. Metadata and gzip timestamp
  # are normalized; there are no symlinks, generated binaries or owner IDs.
  with out.open('xb') as raw,gzip.GzipFile(filename='',mode='wb',fileobj=raw,mtime=0,compresslevel=9) as gz,tarfile.open(fileobj=gz,mode='w|',format=tarfile.USTAR_FORMAT) as tar:
   for item,rel in sorted(files()+[(m,MANIFEST)],key=lambda x:x[1]):
    info=tarfile.TarInfo('Keal-VM-0.0.2-Preview-source/'+rel);info.size=item.stat().st_size;info.mode=0o755 if item.read_bytes().startswith(b'#!') else 0o644;info.mtime=0;info.uid=info.gid=0;info.uname=info.gname=''
    with item.open('rb') as f:tar.addfile(info,f)
  sha=hashlib.sha256(out.read_bytes()).hexdigest()
  with Path(str(out)+'.sha256').open('x') as f:f.write(sha+'  '+out.name+'\n')
  print(json.dumps({'archive':str(out),'sha256':sha,'bytes':out.stat().st_size,'files':len(files())+1,'source_manifest_verified':True},indent=2))
 else:print('SOURCE_MANIFEST_OK files='+str(len(files()))+' (manifest excludes itself)')
 return 0
if __name__=='__main__':raise SystemExit(main())
