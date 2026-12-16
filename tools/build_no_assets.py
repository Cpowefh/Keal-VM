#!/usr/bin/env python3
"""Build a separately signed development APK without any assets directory.
Uses the verified full APK as input; DEX/resources/native bytes are preserved.
Never installs, launches, uploads, modifies the input or copies signing keys.
"""
from pathlib import Path
import argparse,datetime,sys,hashlib,json,os,re,shutil,subprocess,zipfile

def digest(path):
 with Path(path).open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def main():
 h=Path.home();p=argparse.ArgumentParser(description=__doc__)
 p.add_argument('--project',type=Path,default=h/'Keal-VM');p.add_argument('--input',type=Path);p.add_argument('--output',type=Path,default=None);a=p.parse_args()
 root=a.project.resolve();src=(a.input or root/'build-manual/Keal-VM-signed.apk').resolve()
 sys.path.insert(0,str(root/'scripts'))
 from miuix_build import host_identity
 _,app_id,version,code=host_identity((root/'host-app/build.gradle').read_text())
 out=(a.output or h/'KF'/f'Keal-Vm-{version}-dev-no-assets.apk').resolve()
 if out.exists():raise SystemExit('Output exists; preserve it or choose another name.')
 out.parent.mkdir(parents=True,exist_ok=True);w=out.parent/'.build'/datetime.datetime.now().strftime('%Y%m%d-%H%M%S');w.mkdir(parents=True,exist_ok=False)
 sdk=Path(os.environ.get('ANDROID_SDK_ROOT',str(root/'.toolchain/android-sdk')));bt=sdk/'build-tools/35.0.0';key=root/'.keys/debug.keystore'
 for file in [src,bt/'zipalign',bt/'lib/apksigner.jar',key]:
  if not file.is_file():raise SystemExit('Missing input: '+str(file))
 def run(tag,args):
  x=subprocess.run(list(map(str,args)),cwd=w,capture_output=True,text=True,timeout=300);(w/(tag+'.log')).write_text(x.stdout+x.stderr)
  if x.returncode:raise RuntimeError(tag+' failed; see '+str(w/(tag+'.log')))
  return x.stdout+x.stderr
 result={'success':False,'kind':'development APK without assets','input':str(src),'output':str(out),'guest_payload_included':False,'App_installed_or_launched':False,'full_Android_boot_verified':False}
 created=False
 try:
  input_hash=digest(src);result['input_sha256']=input_hash
  signature=run('input-signature',['java','-jar',bt/'lib/apksigner.jar','verify','--verbose','--print-certs',src])
  cert=re.search(r'Signer #1 certificate SHA-256 digest: ([0-9a-f]{64})',signature);assert cert,'Input certificate missing'
  unaligned=w/'no-assets-unaligned.apk';expected={};removed=[];native=[]
  with zipfile.ZipFile(src) as before,zipfile.ZipFile(unaligned,'x') as after:
   names=before.namelist();assert len(names)==len(set(names)),'Duplicate input members';assert before.testzip() is None
   for info in before.infolist():
    name=info.filename
    if name.rstrip('/').lower()=='assets' or name.lower().startswith('assets/'):
     removed.append(name);continue
    if name.upper().startswith('META-INF/') and (name.upper().endswith(('.RSA','.DSA','.EC','.SF')) or name.upper()=='META-INF/MANIFEST.MF'):continue
    assert not name.startswith('/') and '..' not in Path(name).parts
    h=hashlib.sha256()
    with before.open(info) as f,after.open(info,'w') as g:
     while chunk:=f.read(1048576):h.update(chunk);g.write(chunk)
    expected[name]=h.hexdigest()
    if name.startswith('lib/'):native.append(name)
  assert removed,'Input has no assets; check selected base'
  aligned=w/'no-assets-aligned.apk';run('zipalign-build',[bt/'zipalign','-f','-P','16','4',unaligned,aligned])
  # apksigner writes to an exclusive temporary delivery, not the final name.
  signed=w/'no-assets-signed.apk';run('sign',['java','-jar',bt/'lib/apksigner.jar','sign','--ks',key,'--ks-pass','pass:android','--key-pass','pass:android','--out',signed,aligned])
  signature=run('output-signature',['java','-jar',bt/'lib/apksigner.jar','verify','--verbose','--print-certs',signed])
  actual=re.search(r'Signer #1 certificate SHA-256 digest: ([0-9a-f]{64})',signature);assert actual and actual[1]==cert[1],'Signing identity changed'
  assert 'Verified using v3 scheme (APK Signature Scheme v3): true' in signature
  run('output-alignment',[bt/'zipalign','-c','-P','16','4',signed])
  badge=run('badging',['aapt2','dump','badging',signed])
  for text in [f"package: name='{app_id}'",f"versionName='{version}'",f"versionCode='{code}'","application-label:'Keal-Vm'","launchable-activity: name='keal.vm.MainActivity'","native-code: 'arm64-v8a'"]:assert text in badge,text
  with zipfile.ZipFile(signed) as z:
   assert z.testzip() is None;names=z.namelist();assert len(names)==len(set(names))
   # apksigner may add fresh JAR signature metadata; all application content
   # must still match byte-for-byte and no unrelated entries are accepted.
   extra=set(names)-set(expected);missing=set(expected)-set(names);assert not missing,missing
   assert all(re.fullmatch(r'META-INF/(?:MANIFEST\.MF|[A-Z0-9_-]+\.(?:SF|RSA|DSA|EC))',x) for x in extra),extra
   result['new_signature_metadata_entries']=sorted(extra)
   assert not any(x.rstrip('/').lower()=='assets' or x.lower().startswith('assets/') for x in names)
   for name,sha in expected.items():
    with z.open(name) as f:assert hashlib.file_digest(f,'sha256').hexdigest()==sha,name+' changed'
   assert 'classes.dex' in names and 'AndroidManifest.xml' in names and 'resources.arsc' in names
   assert 'lib/arm64-v8a/libandroidx.graphics.path.so' in native and len(native)==17,'Wrong native module set'
  assert digest(src)==input_hash,'Input changed during packaging'
  # Exclusive destination; cannot overwrite another build.
  with signed.open('rb') as f,out.open('xb') as g:shutil.copyfileobj(f,g,1048576)
  sha=digest(out);assert sha==digest(signed)
  with Path(str(out)+'.sha256').open('x') as f:f.write(sha+'  '+out.name+'\n')
  result.update(success=True,sha256=sha,bytes=out.stat().st_size,input_unchanged=True,assets_entries=0,removed_asset_entries=len(removed),removed_assets=removed,retained_entries=len(expected),native_modules=len(native),all_retained_content_sha256_matched=True,certificate_sha256=actual[1],signature_v3=True,zipalign_16KiB=True,applicationId=app_id,application_label='Keal-Vm',input_payload_not_modified=True)
  for f in [unaligned,aligned,signed,signed.with_suffix('.apk.idsig')]:f.unlink(missing_ok=True)
  with (out.parent/'verification.json').open('x') as f:f.write(json.dumps(result,ensure_ascii=False,indent=2)+'\n')
  print(json.dumps(result,ensure_ascii=False,indent=2))
 except BaseException as e:result['error']=repr(e);raise
 finally:(w/'result.json').write_text(json.dumps(result,ensure_ascii=False,indent=2)+'\n')
if __name__=='__main__':main()
