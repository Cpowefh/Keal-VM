#!/usr/bin/env python3
"""Case-insensitive byte/path scan of publishing files or an archive.
The forbidden term is an explicit CLI input, never embedded in source files.
"""
from pathlib import Path
import argparse,json,tarfile

def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--root',type=Path);p.add_argument('--archive',type=Path);p.add_argument('--forbid',required=True);a=p.parse_args()
 if bool(a.root)==bool(a.archive):p.error('choose exactly one input')
 term=a.forbid.encode().lower();assert term;hits=[];files=0
 def scan(name,stream):
  nonlocal files
  files+=1
  if term in name.encode().lower():hits.append({'path':name,'kind':'path'})
  tail=b'';offset=0
  while chunk:=stream.read(1024*1024):
   data=tail+chunk;at=data.lower().find(term)
   if at>=0:hits.append({'path':name,'kind':'content','offset':offset-len(tail)+at})
   offset+=len(chunk);tail=data[-(len(term)-1):] if len(term)>1 else b''
 if a.root:
  for f in sorted(a.root.rglob('*')):
   if f.is_symlink():raise SystemExit('Refuse symlink '+str(f))
   if f.is_file():
    with f.open('rb') as stream:scan(str(f.relative_to(a.root)),stream)
 else:
  with tarfile.open(a.archive,'r:*') as t:
   for m in t:
    if not m.isfile():raise SystemExit('Expected regular file: '+m.name)
    with t.extractfile(m) as stream:scan(m.name,stream)
 result={'success':not hits,'files_scanned':files,'hit_count':len(hits),'hits':hits};print(json.dumps(result,indent=2));return int(bool(hits))
if __name__=='__main__':raise SystemExit(main())
