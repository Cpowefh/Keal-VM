#!/usr/bin/env python3
"""Isolated exporter gating tests. Never touches the actual Download directory."""
from pathlib import Path
import copy,hashlib,json,subprocess,sys,tempfile
R=Path(__file__).resolve().parents[1];checks=0
(R/'diagnostics').mkdir(parents=True,exist_ok=True)
with tempfile.TemporaryDirectory(prefix='export-gate-',dir=R/'diagnostics') as tmp:
 root=Path(tmp);(root/'tools').mkdir();(root/'host-app').mkdir();(root/'build-manual').mkdir();review=root/'diagnostics/review';review.mkdir(parents=True);out=root/'download';out.mkdir()
 source=(R/'tools/export_verified_candidate.py').read_text();source=source.replace("OUT=Path('/storage/emulated/0/Download/Keal-VM')","OUT=R/'download'")
 script=root/'tools/export_verified_candidate.py';script.write_text(source)
 (root/'host-app/build.gradle').write_text('versionCode 53\nversionName "0.53-installd-owner-vibrator"\n')
 apk=root/'build-manual/Keal-VM-signed.apk';apk.write_bytes(b'isolated test fixture NOT AN APK');identity=hashlib.sha256(apk.read_bytes()).hexdigest()
 sentinel=out/'old.log';sentinel.write_bytes(b'old-log-must-survive-denials');kept=out/'keep.apk';kept.write_bytes(b'keep-old-apk')
 (review/'REVIEW.md').write_text('Isolated exporter gate fixture, not production verification.')
 frozen=root/'production.rs';frozen.write_text('frozen source')
 (review/'source-sha256.json').write_text(json.dumps({'production.rs':hashlib.sha256(frozen.read_bytes()).hexdigest()}))
 baseline={
  'packaged-final-result.json':{'success':True,'apk_sha256':identity,'original_signer':True,'signature_v3':True,'zipalign_16KiB':True},
  'canonical-final-result.json':{'regression_suite_passed':True,'apk_sha256':identity,'full_Android_boot_verified':False,'installed_app_device_retest_performed':False,'system_server_attempt_result':'FAILED_FATAL'},
  'exact-display-final-result.json':{'success':True,'apk_sha256':identity},
  'composer-final-result.json':{'returncode':0,'apk_sha256':identity}}
 def write_results(data):
  for name,j in data.items():(review/name).write_text(json.dumps(j))
 def run(ok=True,dry=True):
  global checks
  before={p.name:p.read_bytes() for p in out.iterdir()}
  cmd=[sys.executable,str(script),'--review-dir',str(review),'--expected-version','53']+(['--dry-run'] if dry else [])
  proc=subprocess.run(cmd,capture_output=True,text=True,timeout=8)
  checks+=1;assert (proc.returncode==0)==ok,(cmd,proc.stdout,proc.stderr)
  if dry or not ok:
   checks+=1;assert before=={p.name:p.read_bytes() for p in out.iterdir()},'denied/dry export mutated output'
  return proc
 write_results(baseline);run()
 for name in baseline:
  data=copy.deepcopy(baseline);data[name]['apk_sha256']='0'*64;write_results(data);run(False)
 for name,key in [('packaged-final-result.json','success'),('canonical-final-result.json','regression_suite_passed'),('exact-display-final-result.json','success'),('packaged-final-result.json','original_signer'),('packaged-final-result.json','signature_v3'),('packaged-final-result.json','zipalign_16KiB')]:
  data=copy.deepcopy(baseline);data[name][key]=False;write_results(data);run(False)
 data=copy.deepcopy(baseline);data['composer-final-result.json']['returncode']=1;write_results(data);run(False)
 data=copy.deepcopy(baseline);data['canonical-final-result.json']['full_Android_boot_verified']=True;write_results(data);run(False)
 data=copy.deepcopy(baseline);data['canonical-final-result.json']['installed_app_device_retest_performed']=True;write_results(data);run(False)
 write_results(baseline);frozen.write_text('changed');run(False);frozen.write_text('frozen source')
 (root/'host-app/build.gradle').write_text('versionCode 54\nversionName "0.54-foreign"\n');run(False)
 (root/'host-app/build.gradle').write_text('versionCode 53\nversionName "0.53-installd-owner-vibrator"\n')
 target=out/'Keal-VM-v53-installd-owner-vibrator.apk';target.write_bytes(b'foreign existing APK');run(False,False);checks+=1;assert target.read_bytes()==b'foreign existing APK';target.unlink()
 proc=run(True,False);j=json.loads(proc.stdout);checks+=1;assert target.read_bytes()==apk.read_bytes() and kept.read_bytes()==b'keep-old-apk'
 checks+=1;assert not sentinel.exists() and (Path(j['history_backup'])/'old.log').read_bytes()==b'old-log-must-survive-denials'
 report=Path(j['development_report']);checks+=1;assert report.name.endswith('-v53.log') and 'NOT an installed-App UID' in report.read_text() and j['candidate_only_not_Android_ready']
print('EXPORT_CANDIDATE_GATE_OK checks='+str(checks)+' isolated_fixture=yes actual_Download_untouched=yes mixed_hash_signer_source_suite_denied=yes old_APK_preserved=yes history_verified_before_delete=yes')
