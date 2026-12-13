#!/usr/bin/env python3
"""Repack a verified local regular-file USTAR using explicit, reviewed rules.
Never patches original ELF/JAR/APK files. Does not install or boot a guest.
"""
from pathlib import Path,PurePosixPath
import argparse,gzip,hashlib,io,json,os,tarfile

def sha(path):
 with Path(path).open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def safe(name):
 p=PurePosixPath(name)
 if p.is_absolute() or '..' in p.parts or name in ('','.'):raise ValueError('Unsafe member: '+name)
 return p.as_posix().removeprefix('./')
def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--input',type=Path,required=True);p.add_argument('--metadata',type=Path,required=True);p.add_argument('--rules',type=Path,required=True);p.add_argument('--output',type=Path,required=True);p.add_argument('--output-metadata',type=Path,required=True);p.add_argument('--report',type=Path,required=True);a=p.parse_args()
 meta=dict(x.split('=',1) for x in a.metadata.read_text().splitlines() if '=' in x);rules=json.loads(a.rules.read_text())
 assert sha(a.input)==meta['archive.sha256'] and a.input.stat().st_size==int(meta['archive.bytes']),'Input archive identity mismatch'
 for dest in [a.output,a.output_metadata,a.report]:
  if dest.exists():raise SystemExit('Output exists: '+str(dest))
 rename=rules.get('rename',{});edits=rules.get('text_replace',{});set_text=rules.get('set_text',{});seen=set();changed=[];count=total=0;used_rename=set();used_edit=set();used_text=set()
 with a.output.open('xb') as raw,gzip.GzipFile(filename='',fileobj=raw,mode='wb',compresslevel=3,mtime=0) as gz,tarfile.open(fileobj=gz,mode='w|',format=tarfile.USTAR_FORMAT) as out,tarfile.open(a.input,'r|gz') as source:
  for member in source:
   assert member.isfile(),'Regular files only';name=safe(member.name);target=safe(rename.get(name,name));assert target not in seen,'Duplicate output';seen.add(target)
   modified=name in edits or name in set_text
   if modified:
    assert member.size<=1048576 and Path(name).suffix not in ('.so','.jar','.apk','.dex','.apex'),'Only small project text configuration may change'
   with source.extractfile(member) as f:
    if modified:
     b=f.read();before=hashlib.sha256(b).hexdigest();s=b.decode('utf-8')
     for item in edits.get(name,[]):
      assert item['from'] in s,'Requested text not present';s=s.replace(item['from'],item['to'])
     if name in edits:used_edit.add(name)
     if name in set_text:s=set_text[name];used_text.add(name)
     b=s.encode();stream=io.BytesIO(b);size=len(b);after=hashlib.sha256(b).hexdigest()
    else:stream=f;size=member.size;before=after=None
    info=tarfile.TarInfo(target);info.size=size;info.mode=member.mode&0o777;info.mtime=0;info.uid=info.gid=0;info.uname=info.gname='';out.addfile(info,stream)
   if target!=name:used_rename.add(name)
   if target!=name or modified:changed.append({'source':name,'target':target,'before_sha256':before,'after_sha256':after})
   total+=size;count+=1
 assert set(rename)==used_rename and set(edits)==used_edit and set(set_text)==used_text,'Unused rules'
 metadata={'version':rules.get('version',meta['version']),'unpacked.bytes':total,'archive.bytes':a.output.stat().st_size,'archive.sha256':sha(a.output)}
 a.output_metadata.write_text(''.join(str(k)+'='+str(v)+'\n' for k,v in metadata.items()))
 report={'success':True,'input_sha256':meta['archive.sha256'],'files':count,'changed':changed,'metadata':metadata,'scope':'explicit project configuration changes only; original binary members streamed unchanged'}
 a.report.write_text(json.dumps(report,indent=2));print(json.dumps(report,indent=2))
if __name__=='__main__':main()
