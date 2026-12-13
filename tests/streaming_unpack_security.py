#!/usr/bin/env python3
"""Adversarial files exercise the real production decoder, not a Python extraction substitute."""
from pathlib import Path
import argparse,gzip,io,json,subprocess,tarfile,tempfile
p=argparse.ArgumentParser();p.add_argument('--decoder',type=Path,required=True);p.add_argument('--work-dir',type=Path,required=True);a=p.parse_args();a.work_dir.mkdir(parents=True,exist_ok=True);base=Path(tempfile.mkdtemp(prefix='stream-security-',dir=a.work_dir));exe=a.decoder.resolve();results=[]
def archive(name,entries):
 target=base/(name+'.tar.gz')
 with tarfile.open(target,'w:gz',format=tarfile.USTAR_FORMAT) as t:
  for path,kind in entries:
   info=tarfile.TarInfo(path)
   if kind=='symlink':info.type=tarfile.SYMTYPE;info.linkname='/tmp/not-permitted';t.addfile(info)
   elif kind=='hardlink':info.type=tarfile.LNKTYPE;info.linkname='system/a';t.addfile(info)
   elif kind=='device':info.type=tarfile.CHRTYPE;t.addfile(info)
   else:info.size=4;t.addfile(info,io.BytesIO(b'data'))
 return target
def check(name,target,expected):
 dest=base/(name+'-root');dest.mkdir();proc=subprocess.run([str(exe),str(target),str(dest),'96'],capture_output=True,text=True,timeout=15)
 assert proc.returncode==expected,(name,proc.returncode,proc.stdout,proc.stderr);results.append({'case':name,'exit':proc.returncode,'address_space_cap_MiB':96})
for name,entries,expected in [('valid',[('system/a','file')],0),('traversal',[('../escape','file')],42),('absolute',[('/tmp/escape','file')],42),('symlink',[('evil','symlink')],42),('hardlink',[('system/a','file'),('evil','hardlink')],42),('device',[('dev/fake','device')],42),('duplicate',[('same','file'),('same','file')],42)]:check(name,archive(name,entries),expected)
raw=base/'valid.tar.gz';truncated=base/'truncated.tar.gz';truncated.write_bytes(raw.read_bytes()[:-7]);check('truncated-gzip',truncated,42)
with gzip.open(raw,'rb') as f:data=bytearray(f.read())
data[0]^=1;corrupt=base/'bad-checksum.tar.gz'
with gzip.open(corrupt,'wb') as f:f.write(data)
check('tar-checksum',corrupt,42)
plain=base/'plain.tar'
with gzip.open(raw,'rb') as f:plain.write_bytes(f.read())
check('uncompressed-input-rejected',plain,42)
crc=base/'bad-gzip-crc.tar.gz';data=bytearray(raw.read_bytes());data[-8]^=1;crc.write_bytes(data);check('gzip-crc',crc,42)
extra=base/'oversized-zero-trailer.tar.gz'
with gzip.open(extra,'wb') as f:
 with gzip.open(raw,'rb') as original:f.write(original.read())
 f.write(bytes(1048576+65536))
check('bounded-zero-trailer',extra,42)
assert not (base/'escape').exists()
(a.work_dir/'result.json').write_text(json.dumps(results,indent=2));print('PASS: bounded production decoder accepts valid USTAR and rejects traversal, absolute paths, symlink/hardlink/device entries, duplicates, truncated gzip and bad checksums')
