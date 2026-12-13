#!/usr/bin/env python3
"""Exercise the production streaming decoder with malformed and unsafe archives."""
import gzip,io,json,subprocess,tarfile,tempfile
from pathlib import Path
r=Path(__file__).resolve().parents[1];d=r/'diagnostics/full-boot-20261201';exe=d/'unpack-cli'
if not exe.is_file():raise SystemExit('Build diagnostics/full-boot-20261201/unpack-cli first, or use tests/streaming_unpack_security.py --decoder PATH --work-dir PATH')
base=Path(tempfile.mkdtemp(prefix='unpack-security-',dir=d))
def archive(name,entries):
    target=base/(name+'.tar.gz')
    with tarfile.open(target,'w:gz',format=tarfile.USTAR_FORMAT) as t:
        for path,kind in entries:
            info=tarfile.TarInfo(path)
            if kind=='link':info.type=tarfile.SYMTYPE;info.linkname='/tmp/should-not-write';t.addfile(info)
            else:info.size=4;t.addfile(info,io.BytesIO(b'data'))
    return target
results=[]
for name,entries,expected in [('valid',[('system/a','file')],0),('traversal',[('../escape','file')],42),('absolute',[('/tmp/escape','file')],42),('symlink',[('evil','link')],42),('duplicate',[('same','file'),('same','file')],42)]:
    target=archive(name,entries);dest=base/(name+'-root');dest.mkdir();p=subprocess.run([str(exe),str(target),str(dest),'96'],capture_output=True,text=True)
    assert p.returncode==expected,(name,p.stdout,p.stderr);results.append({'test':name,'exit':p.returncode})
raw=base/'valid.tar.gz';broken=base/'broken.tar.gz';broken.write_bytes(raw.read_bytes()[:-7]);dest=base/'broken-root';dest.mkdir();p=subprocess.run([str(exe),str(broken),str(dest),'96'],capture_output=True,text=True);assert p.returncode==42;results.append({'test':'truncated-gzip','exit':p.returncode})
with gzip.open(raw,'rb') as f:data=bytearray(f.read())
data[0]^=1
corrupt=base/'bad-checksum.tar.gz'
with gzip.open(corrupt,'wb') as f:f.write(data)
dest=base/'checksum-root';dest.mkdir();p=subprocess.run([str(exe),str(corrupt),str(dest),'96'],capture_output=True,text=True);assert p.returncode==42;results.append({'test':'tar-checksum','exit':p.returncode})
assert not (base/'escape').exists()
(d/'unpack-security-result.json').write_text(json.dumps(results,indent=2))
print('PASS: production decoder accepts valid USTAR and rejects traversal, absolute paths, symlink entries, duplicates, truncated gzip and checksum corruption under 96MiB address-space cap')
