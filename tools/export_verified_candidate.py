#!/usr/bin/env python3
"""Export a verified TEST CANDIDATE, never install/start it or claim Android ready."""
from pathlib import Path
import argparse,datetime,hashlib,json,os,re,shutil,stat,sys
R=Path(__file__).resolve().parents[1]
p=argparse.ArgumentParser();p.add_argument('--review-dir',type=Path,default=R/'diagnostics/review-20261213-v53-installd-owner');p.add_argument('--expected-version',default=re.search(r'(?m)^\s*versionCode\s+(\d+)',(R/'host-app/build.gradle').read_text()).group(1));p.add_argument('--dry-run',action='store_true');a=p.parse_args()
D=a.review_dir.resolve();assert D.is_relative_to(R/'diagnostics') and not D.is_symlink()
OUT=Path('/storage/emulated/0/Download/Keal-VM');APK=R/'build-manual/Keal-VM-signed.apk'
def digest(path):
 with Path(path).open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def load(name):return json.loads((D/name).read_text())
packaged=load('packaged-final-result.json');canonical=load('canonical-final-result.json');display=load('exact-display-final-result.json');composer=load('composer-final-result.json')
identity=digest(APK)
assert packaged['success'] and canonical['regression_suite_passed'] and display['success'] and composer['returncode']==0
assert all(result['apk_sha256']==identity for result in [packaged,canonical,display,composer]),'mixed APK verification identities'
assert packaged['original_signer'] and packaged['signature_v3'] and packaged['zipalign_16KiB']
assert canonical['full_Android_boot_verified'] is False and not canonical['installed_app_device_retest_performed']
source_hashes=load('source-sha256.json');assert all(digest(R/p)==h for p,h in source_hashes.items()),'source changed after verified candidate freeze'
version=re.search(r'(?m)^\s*versionCode\s+(\d+)',(R/'host-app/build.gradle').read_text()).group(1);assert version==a.expected_version
version_name=re.search(r'(?m)^\s*versionName\s+"([^"]+)"',(R/'host-app/build.gradle').read_text()).group(1)
suffix=version_name.split('-',1)[1];assert re.fullmatch(r'[a-z0-9-]+',suffix),'unsafe version name'
name='Keal-VM-v'+version+'-'+suffix+'.apk';destination=OUT/name
if a.dry_run:
 print(json.dumps({'dry_run':True,'all_required_results_same_APK':True,'apk_sha256':identity,'candidate_only_not_Android_ready':True,'would_export':str(destination),'logs_not_modified':True},indent=2));raise SystemExit(0)
OUT.mkdir(exist_ok=True)
# Copy to the final APK name exclusively. No existing APK is ever overwritten.
if destination.exists():assert destination.is_file() and not destination.is_symlink() and digest(destination)==identity,'existing different APK preserved'
else:
 with destination.open('xb') as target,APK.open('rb') as source:shutil.copyfileobj(source,target,1024*1024);target.flush();os.fsync(target.fileno())
 assert digest(destination)==identity
now=datetime.datetime.now().astimezone();stamp=now.strftime('%Y%m%d-%H%M%S');backup=D/('download-logs-before-'+stamp);backup.mkdir(exist_ok=False);old=[]
for p in sorted(OUT.iterdir()):
 if p.suffix.lower() not in ['.log','.txt']:continue
 st=p.lstat()
 if not stat.S_ISREG(st.st_mode):raise RuntimeError('Nonregular historical log preserved: '+p.name)
 target=backup/p.name;shutil.copy2(p,target);assert digest(p)==digest(target)
 old.append((p,st,digest(target)))
for p,st,h in old:
 current=p.lstat();assert (current.st_dev,current.st_ino,current.st_size,current.st_mtime_ns)==(st.st_dev,st.st_ino,st.st_size,st.st_mtime_ns),'log changed during export; no further cleanup'
 p.unlink()
report=OUT/(stamp+'-v'+version+'.log')
header='Keal-VM v'+version+' development verification report\n'+now.isoformat()+'\nThis is NOT an installed-App UID run export. No App installation/launch, Shizuku, adb or Logcat. Canonical suite pass is NOT Android ready. Real guest desktop and in-guest APK install/run remain incomplete.\n\n'
with report.open('x') as f:
 f.write(header);f.write((D/'REVIEW.md').read_text())
 for label,data in [('packaged',packaged),('canonical-summary',{k:v for k,v in canonical.items() if not isinstance(v,(dict,list))}),('display-static',display),('composer-summary',{k:v for k,v in composer.items() if k!='component_tests'})]:f.write('\n\n### '+label+'\n'+json.dumps(data,indent=2)+'\n')
 f.flush();os.fsync(f.fileno())
result={'candidate_only_not_Android_ready':True,'host_App_installed_or_launched':False,'App_UID_acceptance_performed':False,'guest_desktop_verified':False,'in_guest_APK_install_run_verified':False,'apk':str(destination),'apk_sha256':identity,'apk_bytes':destination.stat().st_size,'development_report':str(report),'history_backup':str(backup),'removed_logs':[p.name for p,st,h in old],'preserved_existing_APKs':True}
(D/'delivery.json').write_text(json.dumps(result,indent=2));print(json.dumps(result,indent=2))
