#!/usr/bin/env python3
"""Explicit configuration repacking preserves binary contents and checks inputs."""
from pathlib import Path
import gzip,hashlib,io,json,os,subprocess,sys,tarfile,tempfile,unittest
R=Path(__file__).resolve().parents[1]
class Repack(unittest.TestCase):
 def test_explicit_names_text_and_binary_identity(self):
  with tempfile.TemporaryDirectory() as temp:
   d=Path(temp);src=d/'base.tar.gz';payload=b'\x7fELF'+bytes(range(256))*16;config=b'system/etc/profile-before.list\n'
   with src.open('wb') as raw,gzip.GzipFile(filename='',fileobj=raw,mode='wb',mtime=0) as gz,tarfile.open(fileobj=gz,mode='w|',format=tarfile.USTAR_FORMAT) as tar:
    for name,data in [('system/bin/tool',payload),('system/etc/profile-before.list',config),('boot-runtime-version.txt',b'before\n')]:
     info=tarfile.TarInfo(name);info.size=len(data);info.mode=0o755 if name.endswith('/tool') else 0o444;tar.addfile(info,io.BytesIO(data))
   meta=d/'input.properties';meta.write_text('version=before\narchive.bytes='+str(src.stat().st_size)+'\narchive.sha256='+hashlib.sha256(src.read_bytes()).hexdigest()+'\n')
   rules=d/'rules.json';rules.write_text(json.dumps({'version':'after','rename':{'system/etc/profile-before.list':'system/etc/profile-after.list'},'text_replace':{'system/etc/profile-before.list':[{'from':'profile-before.list','to':'profile-after.list'}]},'set_text':{'boot-runtime-version.txt':'after\n'}}))
   out=d/'output.tar.gz';outmeta=d/'output.properties';report=d/'report.json';cmd=[sys.executable,R/'tools/repack_boot.py','--input',src,'--metadata',meta,'--rules',rules,'--output',out,'--output-metadata',outmeta,'--report',report]
   p=subprocess.run(list(map(str,cmd)),capture_output=True,text=True,env=dict(os.environ,PYTHONDONTWRITEBYTECODE='1'));self.assertEqual(p.returncode,0,p.stderr)
   with tarfile.open(out) as tar:
    self.assertEqual(tar.getnames(),['system/bin/tool','system/etc/profile-after.list','boot-runtime-version.txt'])
    self.assertEqual(tar.extractfile('system/bin/tool').read(),payload)
    self.assertEqual(tar.extractfile('system/etc/profile-after.list').read(),b'system/etc/profile-after.list\n')
    self.assertEqual(tar.extractfile('boot-runtime-version.txt').read(),b'after\n')
   result=json.loads(report.read_text());self.assertTrue(result['success']);self.assertEqual(result['files'],3)
   self.assertIn(hashlib.sha256(out.read_bytes()).hexdigest(),outmeta.read_text())
   # Exclusive output and exact input hashes are mandatory, not optional modes.
   p=subprocess.run(list(map(str,cmd)),capture_output=True,text=True);self.assertNotEqual(p.returncode,0)
   out.unlink();outmeta.unlink();report.unlink();meta.write_text(meta.read_text().replace(hashlib.sha256(src.read_bytes()).hexdigest(),'0'*64))
   p=subprocess.run(list(map(str,cmd)),capture_output=True,text=True);self.assertNotEqual(p.returncode,0);self.assertFalse(out.exists())
if __name__=='__main__':unittest.main(verbosity=2)
