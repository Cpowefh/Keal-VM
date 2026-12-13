"""Bounded disk use for completed, explicitly managed installer test fixtures.
Logs/results/native evidence are retained. Only two reproducible bulky inputs
are removed, after their hash manifest has been durably written to the archive.
Caller owns canonical-regression flock and must not archive a running fixture.
"""
from pathlib import Path
import hashlib,json,os,stat,time
BULKY_INPUTS=('signed-production-input.apk','apex-supplement.tar.gz')
def _regular_inputs(directory):
 if directory.is_symlink() or not directory.is_dir():raise ValueError('unsafe managed installer directory')
 items=[]
 for name in BULKY_INPUTS:
  path=directory/name
  try:st=path.lstat()
  except FileNotFoundError:continue
  if not stat.S_ISREG(st.st_mode):raise ValueError('unsafe copied installer input: '+name)
  items.append((path,st))
 return items

def trim_archived_installer_inputs(directory):
 directory=Path(directory);items=_regular_inputs(directory);records=[]
 for path,st in items:
  with path.open('rb') as f:sha=hashlib.file_digest(f,'sha256').hexdigest()
  records.append({'name':path.name,'bytes':st.st_size,'sha256':sha,'reason':'completed managed fixture copy; original signed APK/payload preserved separately'})
 manifest=directory/'retired-inputs.json';temporary=directory/'retired-inputs.pending'
 if manifest.is_symlink() or temporary.exists() or temporary.is_symlink():raise ValueError('unsafe archive manifest')
 if manifest.exists():
  old=json.loads(manifest.read_text());records=[x for x in old['inputs'] if x['name'] not in {r['name'] for r in records}]+records
 with temporary.open('x') as out:
  json.dump({'format':1,'inputs':records,'preserved':'all logs, result JSON, original diagnostic code and native outputs'},out,indent=2);out.flush();os.fsync(out.fileno())
 os.replace(temporary,manifest)
 dirfd=os.open(directory,os.O_RDONLY|os.O_DIRECTORY)
 try:
  os.fsync(dirfd)
  for path,st in items:
   now=path.lstat()
   if (now.st_dev,now.st_ino,now.st_size,now.st_mtime_ns)!=(st.st_dev,st.st_ino,st.st_size,st.st_mtime_ns):raise RuntimeError('fixture input changed while archiving')
   path.unlink()
  os.fsync(dirfd)
 finally:os.close(dirfd)
 return {'retired_bytes':sum(st.st_size for _,st in items),'retired_inputs_manifest':str(manifest),'copied_inputs_removed':len(items),'logs_results_preserved':True}

def archive_installer_fixture(source,history):
 source=Path(source);history=Path(history)
 _regular_inputs(source) # Fail before any rename if a target is a symlink.
 if history.is_symlink():raise ValueError('unsafe archive directory')
 history.mkdir(parents=True,exist_ok=True)
 target=history/('apex-installer-'+str(time.time_ns()))
 if target.exists() or target.is_symlink():raise FileExistsError(target)
 source.rename(target)
 return {'archived_fixture':str(target),**trim_archived_installer_inputs(target)}
