#!/usr/bin/env python3
"""Explicit managed-fixture cleanup. Dry-run by default; no wildcard project wipe.
Preserves source, signatures, original payloads, canonical baseline, current APK,
all result/stdout/stderr logs and current graphics/production runtime roots.
Never follows symlinks. Serializes with canonical regression's real flock.
"""
from pathlib import Path
import argparse,fcntl,hashlib,json,os,shutil,stat,subprocess,time
ROOT=Path(__file__).resolve().parents[1]

def safe_path(relative):
 p=ROOT/relative
 assert not p.is_symlink(),f'refuse symlink target: {p}'
 assert p.resolve().is_relative_to(ROOT) and p.resolve()!=ROOT
 for parent in p.parents:
  if parent==ROOT:break
  assert not parent.is_symlink(),f'refuse symlink ancestor: {parent}'
 return p

def selected():
 history=safe_path('diagnostics/apex-service-20261203/run-history')
 integration=safe_path('diagnostics/apex-service-20261203/integration')
 for parent in [history,integration]:
  if not parent.exists():continue
  for p in sorted(parent.iterdir()):
   if p.is_symlink() or not p.is_dir():continue
   if parent==history and not p.name.startswith('apex-installer-'):continue
   if parent==integration and not p.name.startswith('production-apex-installer'):continue
   for n in ['signed-production-input.apk','apex-supplement.tar.gz']:
    child=p/n
    if child.is_file():yield child.relative_to(ROOT),'obsolete copied installer input; result/logs retained'
 for name in ['diagnostics/apex-service-20261203/integration/production-boot-root',
              'diagnostics/app-v10-20261202/integration/production-boot-root',
              'diagnostics/property-service-20261203/integration/production-boot-root',
              'diagnostics/shared-memory-20261203/integration/production-boot-root',
              'diagnostics/review-20261205-continue/hidl-test-run/guest-root',
              'diagnostics/native-regression/boot-root']:
  if (ROOT/name).exists():yield Path(name),'obsolete extracted managed guest root; pinned original payloads retained'
 # These are generated DEX/disassembly caches, not handwritten diagnostic code.
 for folder in ['diagnostics/shared-memory-file-backend/inspection','diagnostics/review-20261205-continue/dex']:
  p=safe_path(folder)
  if p.exists():
   for f in sorted(p.iterdir()):
    if f.is_file() and f.suffix in ['.dex','.dexdump','.dump']:
     yield f.relative_to(ROOT),'generated DEX/disassembly cache; original framework JARs retained'
 # Exact developer-only extracted DEX copies, not original framework JARs
 # or handwritten disassembly annotations. Preserve extracted method evidence.
 import zipfile
 jar=safe_path('redroid15/fullroot/system/framework/services.jar')
 copies=[safe_path('diagnostics/review-20261206-app-v38/'+name) for name in ['services-primary.dex','services-secondary.dex']]
 if jar.is_file() and any(p.is_file() for p in copies):
  with zipfile.ZipFile(jar) as z:
   originals={hashlib.sha256(z.read(n)).hexdigest() for n in z.namelist() if n.endswith('.dex')}
  for p in copies:
   if p.is_file() and digest(p) in originals:yield p.relative_to(ROOT),'byte-identical extracted DEX cache; original services.jar and targeted disassembly retained'
 # Only unsigned/alignment inputs; NEVER the final signed APK/classes/lib.
 if (ROOT/'build-manual/Keal-VM-signed.apk').is_file():
  for name in ['build-manual/apk/keal_vm-unaligned.apk','build-manual/apk/Keal-VM.apk']:
   if (ROOT/name).is_file():yield Path(name),'regenerable signing/alignment input; final signed APK and native/classes retained'
 # Only byte-identical historical copies, never a unique old version.
 # Keep one original APK at its evidence location and record its digest.
 for remove,keep in [
  ('diagnostics/review-20261206-thread-isolation/baseline-v25-internal.apk','diagnostics/review-20261206-graphics/baseline-v26-graphics.apk'),
  ('diagnostics/full-boot-20261201/baseline/baseline-v9-device.apk','diagnostics/app-v10-20261202/baseline/baseline-v9.apk')]:
  candidate,canonical=safe_path(remove),safe_path(keep)
  if candidate.is_file() and canonical.is_file() and candidate.stat().st_size==canonical.stat().st_size and digest(candidate)==digest(canonical):
   yield Path(remove),'byte-identical redundant historical APK; retained '+keep+' sha256='+digest(canonical)
 for folder in ['tests/__pycache__','tools/__pycache__','scripts/__pycache__','diagnostics/property-service-20261203/__pycache__','diagnostics/shared-memory-20261203/__pycache__','diagnostics/apex-service-20261203/tools/__pycache__']:
  if (ROOT/folder).exists():yield Path(folder),'Python bytecode cache'

def entries(path):
 if path.is_dir():
  for here,dirs,files in os.walk(path,followlinks=False):
   for n in dirs+files:yield Path(here)/n
 else:yield path

def blocks(path):return sum(x.lstat().st_blocks*512 for x in entries(path))
def digest(path):
 with path.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def protected():
 names=['.keys/debug.keystore','redroid15/rootfs.tar.gz','redroid15/arm64-manifest.json','host-app/src/main/assets/boot-rootfs.tar.gz','host-app/src/main/assets/apex-supplement.tar.gz','build-manual/Keal-VM-signed.apk','host-app/src/main/assets/graphics-supplement.tar.gz','host-app/artwork/launcher.svg','host-app/src/main/assets/guest-apps.tar.gz','host-app/src/main/assets/guest-apps-manifest.json','diagnostics/review-20261206-app-v38/baseline-v38.apk','diagnostics/review-20261206-graphics/baseline-v26-graphics.apk','diagnostics/app-v10-20261202/baseline/baseline-v9.apk','diagnostics/review-20261206-graphics/source-after-graphics-repairs.tar.gz']
 return {n:digest(safe_path(n)) for n in names}
def main():
 ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--apply',action='store_true');ap.add_argument('--report-dir',type=Path,default=Path('diagnostics/review-20261206-composer-cleanup/cleanup'));a=ap.parse_args()
 assert (ROOT/'scripts/build_manual.sh').is_file() and (ROOT/'host-app/src/main/AndroidManifest.xml').is_file()
 lockfile=safe_path('diagnostics/apex-service-20261203/canonical-regression.lock');lockfile.parent.mkdir(parents=True,exist_ok=True)
 lock=lockfile.open('a');fcntl.flock(lock,fcntl.LOCK_EX|fcntl.LOCK_NB)
 processes=subprocess.check_output(['ps','-A','-o','pid,args'],text=True)
 unsafe=[line for line in processes.splitlines() if any(s in line for s in ['libguestlinker.so','/units/boot-capture-cli','tests/termux_regression.py','tests/guest_graphics_integration.py','tests/guest_suspend_control_integration.py','tests/guest_composer_integration.py','scripts/build_manual.sh','/boot-trace-cli','run-diagnostic.py','run_boot_diagnostic.py'])]
 assert not unsafe,'Refuse cleanup while guest/regression processes are running: '+repr(unsafe)
 candidates=[(safe_path(str(n)),reason) for n,reason in selected()]
 candidates=list(dict((str(p),(p,reason)) for p,reason in candidates).values())
 report=safe_path(str(a.report_dir));report.mkdir(parents=True,exist_ok=True)
 plan={'started_epoch':time.time(),'apply':a.apply,'project':str(ROOT),'estimated_allocated_bytes':sum(blocks(p) for p,_ in candidates),'items':[{'path':str(p.relative_to(ROOT)),'allocated_bytes':blocks(p),'reason':reason} for p,reason in candidates]}
 (report/('plan-apply.json' if a.apply else 'plan-dry-run.json')).write_text(json.dumps(plan,indent=2))
 print(json.dumps({'apply':a.apply,'candidate_count':len(candidates),'estimated_GiB':plan['estimated_allocated_bytes']/2**30,'plan':str(report)},indent=2),flush=True)
 if not a.apply:return
 before=protected();(report/'protected-before.json').write_text(json.dumps(before,indent=2));free_before=shutil.disk_usage(ROOT).free;removed=[]
 with (report/'removed-file-manifest.jsonl').open('a') as mf:
  for p,reason in candidates:
   count=0;allocated=blocks(p)
   for f in entries(p):
    st=f.lstat();record={'path':str(f.relative_to(ROOT)),'size':st.st_size,'mode':stat.S_IMODE(st.st_mode)}
    if stat.S_ISLNK(st.st_mode):record['symlink_target']=os.readlink(f)
    elif stat.S_ISREG(st.st_mode):record['sha256']=digest(f)
    else:record['type']='directory-or-special'
    mf.write(json.dumps(record)+'\n');count+=1
   mf.flush();os.fsync(mf.fileno())
   if p.is_dir():shutil.rmtree(p)
   else:p.unlink()
   item={'path':str(p.relative_to(ROOT)),'allocated_bytes':allocated,'entries':count,'reason':reason};removed.append(item);print('REMOVED '+str(p.relative_to(ROOT))+' bytes='+str(allocated),flush=True)
 after=protected();assert after==before,'Protected file changed during cleanup'
 result={'finished_epoch':time.time(),'removed':removed,'removed_allocated_bytes':sum(x['allocated_bytes'] for x in removed),'filesystem_free_delta':shutil.disk_usage(ROOT).free-free_before,'protected_sha256_unchanged':True,'protected':after,'original_logs_results_source_keys_and_current_build_preserved':True}
 (report/'result.json').write_text(json.dumps(result,indent=2));print(json.dumps({k:v for k,v in result.items() if k not in ['removed','protected']},indent=2),flush=True)
if __name__=='__main__':main()
