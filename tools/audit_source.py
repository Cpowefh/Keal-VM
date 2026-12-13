#!/usr/bin/env python3
"""Audit a source-only snapshot without compiling or modifying it."""
from pathlib import Path
import argparse,ast,json,re,subprocess,sys
R=Path(__file__).resolve().parents[1]
EXCLUDED={'.git','.gradle','.cxx','.toolchain','build','build-manual','build-assets','diagnostics','target','redroid15','rootfs','aosp','reference','minimal-elf','__pycache__','.pytest_cache'}
BINARY_EXT={'.apk','.aab','.dex','.class','.jar','.so','.a','.o','.img','.zip','.gz','.xz','.zst','.tgz'}
SECRET_EXT={'.keystore','.jks','.p12','.pfx','.pem','.key'}
def source_files():
 for p in sorted(R.rglob('*')):
  rel=p.relative_to(R)
  if any(x in EXCLUDED for x in rel.parts) or rel.parts[:3]==('tests','fixtures','external'):continue
  yield p,rel

def main():
 parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--json',action='store_true');a=parser.parse_args()
 problems=[];warnings=[];counts={'files':0,'python_parsed':0,'shell_parsed':0}
 for p,rel in source_files():
  if p.is_symlink():problems.append(f'symlink not allowed in source snapshot: {rel}');continue
  if not p.is_file():continue
  counts['files']+=1;b=p.read_bytes()
  if b[:4] in (b'\x7fELF',b'dex\n') or p.suffix.lower() in BINARY_EXT:problems.append(f'compiled/archive artifact: {rel}')
  if p.suffix.lower() in SECRET_EXT or p.name=='.env' or p.name.startswith('.env.') or any(x in ('.keys','.ssh') for x in rel.parts):problems.append(f'credential path: {rel}')
  try:s=b.decode('utf-8')
  except UnicodeError:continue # PNG resources are intentionally included.
  if re.search(r'-----BEGIN (?:[A-Z ]+ )?PRIVATE KEY-----|gh[pousr]_[A-Za-z0-9]{30,}|github_pat_[A-Za-z0-9_]{30,}',s):problems.append(f'possible private key/token: {rel}')
  if p.suffix=='.py':
   try:tree=ast.parse(s,filename=str(rel));counts['python_parsed']+=1
   except SyntaxError as e:problems.append(f'{rel}: {e}');continue
   # Read-time source fixtures in this package must exist. Generated outputs
   # and external binary/history inputs are handled by explicit prerequisites.
   for node in ast.walk(tree):
    if not isinstance(node,ast.Constant) or not isinstance(node.value,str):continue
    value=node.value
    if value.startswith(('tests/fixtures/','tools/graphics-library-paths.list')) and Path(value).suffix in ('.c','.cpp','.h','.inc','.py','.java','.kt','.list') and not (R/value).is_file():problems.append(f'missing source fixture {value} referenced by {rel}')
    if value.startswith('diagnostics/') and Path(value).suffix in ('.py','.c','.cpp','.h','.java','.inc'):
     # Generated development trace sources have intentional output paths.
     generated={'diagnostics/review-20261206-extension-init/broker-surface-trace.c','diagnostics/review-20261207-app-v41/broker-original-health-diagnostic.c'}
     if value not in generated:warnings.append(f'review source-like diagnostic path (may be an isolated test fixture/output): {rel}: {value}')
  elif p.suffix=='.sh':
   proc=subprocess.run(['bash','-n',str(p)],capture_output=True,text=True)
   if proc.returncode:problems.append(f'{rel}: {proc.stderr.strip()}')
   else:counts['shell_parsed']+=1
 for rel in ['settings.gradle','build.gradle','gradle.properties','LICENSE','README.md','docs/BUILDING.md','docs/TESTING.md','THIRD_PARTY_NOTICES.md','tests/private_transport_contract.c','tools/run_boot_diagnostic.py']:
  if not (R/rel).is_file():problems.append('required file missing: '+rel)
 result={'success':not problems,**counts,'problems':problems,'manual_review_notes':sorted(set(warnings)),'scope':'source-only static audit; not proof of absence of secrets or build/boot success'}
 print(json.dumps(result,ensure_ascii=False,indent=2))
 return int(bool(problems))
if __name__=='__main__':raise SystemExit(main())
