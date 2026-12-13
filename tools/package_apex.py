#!/usr/bin/env python3
"""Build a complete, additive factory-APEX supplement from the pinned LOCAL image.
No fabricated module identity, downloads, ELF edits or external project's code.
This does not mount/update APEX packages; it materializes their original files.
"""
import argparse,gzip,hashlib,json,os,re,subprocess,tarfile,zipfile
from pathlib import Path
import package_boot
R=Path(__file__).resolve().parents[1];IMAGE=R/'redroid15/fullroot';VERSION='20261203-apex-v1'
def digest(p):
 with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def varint(b,p):
 value=0
 for shift in range(0,70,7):
  if p>=len(b):raise ValueError('Truncated APEX manifest')
  c=b[p];p+=1;value|=(c&127)<<shift
  if not c&128:return value,p
 raise ValueError('Oversized APEX varint')
def identity(data):
 fields={};p=0
 while p<len(data):
  tag,p=varint(data,p);wire=tag&7;key=tag>>3
  if not key:raise ValueError('Invalid protobuf field')
  if wire==0:value,p=varint(data,p)
  elif wire==2:
   size,p=varint(data,p)
   if p+size>len(data):raise ValueError('Truncated APEX field')
   value=data[p:p+size];p+=size
  elif wire==1:p+=8;continue
  elif wire==5:p+=4;continue
  else:raise ValueError('Unsupported manifest wire type')
  fields.setdefault(key,[]).append(value)
 name=fields[1][0].decode('utf-8');version=fields[2][0]
 if not name or any(c not in 'abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-' for c in name) or not isinstance(version,int) or version<0 or version>9223372036854775807:raise ValueError('Invalid real APEX identity')
 # apex_manifest.proto: version_name is field 5; absent means the real empty default.
 value=fields.get(5,[b''])[0]
 if not isinstance(value,bytes):raise ValueError('Invalid actual version_name')
 return name,version,value.decode('utf-8')
def tree(logical,ancestors=()):
 actual=package_boot.source(logical).resolve();actual.relative_to(IMAGE.resolve())
 if actual.is_dir():
  if actual in ancestors or len(ancestors)>64:raise ValueError('APEX directory cycle')
  for item in sorted(actual.iterdir()):
   if item.name=='.expanded':continue # Local extraction tool stamp, NOT image content.
   yield from tree(str(Path(logical)/item.name),ancestors+(actual,))
 elif actual.is_file():yield str(Path(logical)),actual
 else:raise ValueError('Unsupported actual APEX entry: '+str(actual))
def base_inventory(archive,metadata):
 if archive.stat().st_size!=int(metadata['archive.bytes']) or digest(archive)!=metadata['archive.sha256']:raise ValueError('Pinned base archive identity mismatch')
 index={};classpath=[];wanted={'system/etc/keal_vm-bootclasspath.list','system/etc/keal_vm-systemserverclasspath.list'};found=set()
 with tarfile.open(archive,mode='r|gz') as tar:
  for entry in tar:
   if not entry.isfile() or entry.name in index:raise ValueError('Unsupported/duplicate base entry')
   with tar.extractfile(entry) as stream:
    if entry.name in wanted:
     if entry.size>1048576:raise ValueError('Base classpath metadata too large')
     data=stream.read();sha=hashlib.sha256(data).hexdigest();classpath+=data.decode('utf-8').splitlines();found.add(entry.name)
    else:sha=hashlib.file_digest(stream,'sha256').hexdigest()
   index[entry.name]=(entry.size,sha)
 if found!=wanted:raise ValueError('Pinned base classpath metadata missing')
 return index,classpath
def manifest_package(path,aapt2):
 result=subprocess.run([str(aapt2),'dump','badging',str(path)],text=True,stdout=subprocess.PIPE,stderr=subprocess.PIPE,check=True)
 match=re.search(r"^package: name='([A-Za-z0-9_.]+)'",result.stdout,re.MULTILINE)
 if not match:raise ValueError('Container AndroidManifest package identity absent: '+str(path))
 return match.group(1)
def main():
 a=argparse.ArgumentParser();a.add_argument('--bootstrap-jar',type=Path,required=True);a.add_argument('--aapt2',type=Path,required=True);args=a.parse_args();bootstrap=args.bootstrap_jar.resolve();aapt2=args.aapt2.resolve()
 if not bootstrap.is_file():raise FileNotFoundError(bootstrap)
 assets=R/'host-app/src/main/assets';props=dict(line.split('=',1) for line in (assets/'boot-runtime.properties').read_text().splitlines() if '=' in line)
 if props['version']!='20261213-keal-vm-boot-v1':raise ValueError('Unsupported base runtime')
 containers={}
 for partition in ('system','system_ext','product','vendor','odm'):
  folder=package_boot.source(partition+'/apex')
  if not folder.is_dir():continue
  for path in sorted(folder.iterdir()):
   if not path.is_file() or path.suffix!='.apex':continue
   logical=partition+'/apex/'+path.name;actual=package_boot.source(logical).resolve();actual.relative_to(IMAGE.resolve())
   with zipfile.ZipFile(actual) as z:raw=z.read('apex_manifest.pb')
   name,version,label=identity(raw)
   if name in containers:raise ValueError('Ambiguous factory APEX: '+name)
   relative=str(actual.relative_to(IMAGE.resolve()));package_name=manifest_package(actual,aapt2);containers[name]=(actual,relative,raw,version,label,partition,package_name)
 base,classpath=base_inventory(assets/'boot-rootfs.tar.gz',props)
 modules=[];files={};trees={}
 for directory in sorted((IMAGE/'apex').iterdir()):
  if not directory.is_dir() or '@' in directory.name or not(directory/'apex_manifest.pb').is_file():continue
  raw=(directory/'apex_manifest.pb').read_bytes();name,version,label=identity(raw)
  if name not in containers:raise ValueError('Missing matching real APEX container: '+name)
  if name in trees:raise ValueError('Duplicate expanded factory APEX: '+name)
  trees[name]=(directory,raw,version,label)
 for name,(path,relative,container_manifest,version,label,partition,package_name) in sorted(containers.items()):
  tree_record=trees.get(name);active=tree_record is not None;tree_path=None;manifest_path=None;manifest_hash=hashlib.sha256(container_manifest).hexdigest();has_classpath=False
  if active:
   directory,raw,tree_version,tree_label=tree_record
   if raw!=container_manifest or (tree_version,tree_label)!=(version,label):raise ValueError('Container/tree identity mismatch: '+name)
   # APEX's actual moduleName is the active /apex/<moduleName> path. This
   # particular extracted factory tree has a distinct extraction-directory
   # basename; rematerialize its original contents at the manifest identity.
   source_path='apex/'+directory.name;tree_path='apex/'+name
   for logical,source in tree(source_path):files[tree_path+logical[len(source_path):]]=source
   manifest_path=tree_path+'/apex_manifest.pb';has_classpath=any(x.startswith('/'+tree_path+'/') for x in classpath)
  files[relative]=path
  modules.append({'name':name,'packageName':package_name,'isActive':active,'treePath':tree_path,'versionCode':version,'versionName':label,'manifestPath':manifest_path,'manifestSha256':manifest_hash,'containerPath':relative,'containerBytes':path.stat().st_size,'containerSha256':digest(path),'partition':partition,'hasClassPathJars':has_classpath})
 if not modules or any(name not in containers for name in trees):raise ValueError('Factory APEX inventory incomplete')
 bootstrap_hash=digest(bootstrap);bootstrap_path='system/framework/keal_vm-bootstrap-'+bootstrap_hash+'.jar';files[bootstrap_path]=bootstrap
 records=[{'path':name,'bytes':path.stat().st_size,'sha256':digest(path)} for name,path in sorted(files.items())]
 catalog={'schema':1,'version':VERSION,'baseArchiveSha256':props['archive.sha256'],'modules':modules,'files':records,'bootstrapPath':bootstrap_path,'bootstrapSha256':bootstrap_hash}
 data=(json.dumps(catalog,ensure_ascii=False,separators=(',',':'))+'\n').encode('utf-8');catalog_name='system/etc/keal_vm-apex/catalog-'+hashlib.sha256(data).hexdigest()+'.json';extra={}
 for record in records:
  name=record['path'];existing=base.get(name)
  if existing is not None:
   if existing!=(record['bytes'],record['sha256']):raise ValueError('Base/image file mismatch: '+name)
  else:extra[name]=files[name]
 target=assets/'apex-supplement.tar.gz';temporary=target.with_suffix(target.suffix+'.tmp')
 unpacked=sum(p.stat().st_size for p in extra.values())+len(data)
 with temporary.open('wb') as raw,gzip.GzipFile(fileobj=raw,mode='wb',compresslevel=3,mtime=0) as gz,tarfile.open(fileobj=gz,mode='w|',format=tarfile.USTAR_FORMAT) as tar:
  for name,path in sorted(extra.items()):
   info=tarfile.TarInfo(name);info.size=path.stat().st_size;info.mode=0o444;info.uid=info.gid=0;info.mtime=0
   with path.open('rb') as source:tar.addfile(info,source)
  import io
  info=tarfile.TarInfo(catalog_name);info.size=len(data);info.mode=0o444;info.mtime=0;tar.addfile(info,io.BytesIO(data))
 os.replace(temporary,target)
 if target.stat().st_size>1073741824 or unpacked>4294967296:raise ValueError('APEX supplement exceeds installer limits')
 metadata={'version':VERSION,'base.archive.sha256':props['archive.sha256'],'archive.bytes':target.stat().st_size,'unpacked.bytes':unpacked,'archive.sha256':digest(target),'catalog.sha256':hashlib.sha256(data).hexdigest(),'bootstrap.sha256':bootstrap_hash,'modules':len(modules),'files.required':len(records),'files.added':len(extra)}
 (assets/'apex-runtime.properties').write_text(''.join(str(k)+'='+str(v)+'\n' for k,v in metadata.items()))
 (R/'diagnostics/apex-service-20261203').mkdir(parents=True,exist_ok=True)
 (R/'diagnostics/apex-service-20261203/generated-catalog.json').write_bytes(data)
 print(json.dumps(metadata,indent=2))
if __name__=='__main__':main()
