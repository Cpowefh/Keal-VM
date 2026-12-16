#!/usr/bin/env python3
"""Run source-only tests on a disposable relocated copy, without guest inputs."""
from pathlib import Path
import hashlib,json,os,shlex,shutil,subprocess,sys,tempfile,time
R=Path(__file__).resolve().parents[1]
SKIP={'.git','.toolchain','diagnostics','build','build-manual','build-assets','.gradle','.cxx','redroid15','rootfs','aosp','reference','minimal-elf','target','__pycache__','.pytest_cache'}
def main():
 started=time.time();results=[]
 with tempfile.TemporaryDirectory(prefix='keal-source-') as temp:
  work=Path(temp);r=work/'relocated source snapshot'
  if any(os.path.lexists(R/name) for name in ('.keys','.ssh','.env')):
   raise SystemExit('Expected a source-only snapshot; private inputs present. Refusing to copy the developer workspace.')
  shutil.copytree(R,r,symlinks=True,ignore=lambda path,names:[n for n in names if n in SKIP])
  if any(p.is_symlink() for p in r.rglob('*')):raise SystemExit('Symlink in relocated source snapshot; refusing to run tests.')
  def run(tag,args):
   proc=subprocess.run(list(map(str,args)),cwd=work,capture_output=True,text=True,timeout=120,env=dict(os.environ,PYTHONDONTWRITEBYTECODE='1'))
   item={'test':tag,'success':proc.returncode==0,'returncode':proc.returncode,'stdout':proc.stdout[-12000:],'stderr':proc.stderr[-12000:]};results.append(item)
   print(('PASS ' if item['success'] else 'FAIL ')+tag,flush=True)
   return item['success']
  run('source-audit',[sys.executable,r/'tools/audit_source.py'])
  for name in ['source_identity_test.py','repack_boot_test.py','clean_diagnostics_test.py','managed_test_artifacts_test.py','launcher_icon_test.py','diagnostic_fixture_lock_test.py','private_ipc_fixture_lock_test.py','export_candidate_gate_test.py']:
   run(name,[sys.executable,r/'tests'/name])
  cpp=r/'host-app/src/main/cpp';cc=shlex.split(os.environ.get('CC','clang'))
  for name in ['private_transport_contract.c','guest_composer_fence_policy_unit.c','guest_composer_present_policy_unit.c','guest_composer_color_policy_unit.c','guest_composer_cpu_stream_unit.c','installd_private_parents_test.c']:
   binary=work/Path(name).stem
   if run(name+' compile',[*cc,'-std=c11','-D_GNU_SOURCE','-O2','-Wall','-Wextra','-pthread','-I'+str(cpp),r/'tests'/name,'-ldl','-lm','-o',binary]):
    run(name+' execute',[binary,*([work] if name=='installd_private_parents_test.c' else [])])
  binary=work/'property-temp-prefix-test'
  if run('property_temp_prefix_test.c compile',[*cc,'-std=c11','-D_GNU_SOURCE','-O2','-Wall','-Wextra','-ffunction-sections','-fdata-sections','-Wl,--gc-sections','-I'+str(cpp),r/'tests/property_temp_prefix_test.c','-o',binary]):
   run('property_temp_prefix_test.c execute',[binary,work])
  # A source-only package must refuse full build/regression without side effects.
  for mode in ['manual','regression']:
   p=subprocess.run([sys.executable,str(r/'tools/check_prerequisites.py'),mode],cwd=work,capture_output=True,text=True,timeout=30)
   try:j=json.loads(p.stdout);ok=p.returncode==2 and not j['success'] and bool(j['missing_or_invalid'])
   except ValueError:ok=False
   results.append({'test':'missing-inputs-refused-'+mode,'success':ok,'returncode':p.returncode})
   print(('PASS ' if ok else 'FAIL ')+'missing-inputs-refused-'+mode,flush=True)
  # Normalize tar/gzip metadata and prove identical-content repackaging.
  archives=[work/'first.tar.gz',work/'second.tar.gz']
  for i,archive in enumerate(archives):
   run('deterministic-source-package-'+str(i+1),[sys.executable,r/'tools/package_source.py',*(['--write-manifest'] if i==0 else []),'--output',archive])
  equal=all(x.is_file() for x in archives) and hashlib.sha256(archives[0].read_bytes()).digest()==hashlib.sha256(archives[1].read_bytes()).digest()
  results.append({'test':'repeated-source-archive-sha256-identical','success':equal})
  print(('PASS ' if equal else 'FAIL ')+'repeated-source-archive-sha256-identical',flush=True)
  result={'success':all(x['success'] for x in results),'checks':len(results),'results':results,'elapsed_seconds':round(time.time()-started,3),'scope':'isolated source-only checks; NO APK build, guest image, App UID, full Android boot or GPU acceptance'}
  print(json.dumps(result,ensure_ascii=False,indent=2))
  return 0 if result['success'] else 1
if __name__=='__main__':raise SystemExit(main())
