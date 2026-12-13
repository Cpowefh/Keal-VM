#!/usr/bin/env python3
"""Original full-framework boot asset builder; uses only the pinned local image.
No downloaded reference implementation, ELF patching or borrowed host libraries.
"""
import argparse
import gzip
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import shutil
import tarfile

ROOT = Path(__file__).resolve().parents[1]
IMAGE = ROOT/'redroid15/fullroot'
STAGE = ROOT/'build-assets/bootpack'
VERSION = '20261213-keal-vm-boot-v1'

def source(logical):
    pending = list(PurePosixPath('/'+str(logical).lstrip('/')).parts)[1:]
    result = []; links = 0
    while pending:
        part = pending.pop(0)
        if part in ('', '.'): continue
        if part == '..':
            if not result: raise ValueError('Guest path escapes image')
            result.pop(); continue
        item = IMAGE.joinpath(*result, part)
        if item.is_symlink():
            links += 1
            if links > 40: raise ValueError('Image symlink loop')
            target = os.readlink(item)
            # Earlier local image preparation created a few absolute in-image aliases.
            # Re-anchor ONLY aliases under this exact image, never an arbitrary host file.
            if target.startswith(str(IMAGE) + '/'):
                target = '/' + target[len(str(IMAGE)) + 1:]
            if target.startswith('/'): result = []
            pending = list(PurePosixPath(target).parts)[int(target.startswith('/')):] + pending
        else: result.append(part)
    path = IMAGE.joinpath(*result)
    return path

def add(logical):
    actual = source(logical)
    if not actual.is_file(): raise FileNotFoundError(str(logical))
    relative = actual.relative_to(IMAGE)
    destination = STAGE/relative
    destination.parent.mkdir(parents=True, exist_ok=True)
    if not destination.exists() or destination.stat().st_size != actual.stat().st_size:
        shutil.copy2(actual, destination)
    return relative

def copy_tree(relative):
    start = source(relative)
    if not start.is_dir(): return
    for base, dirs, files in os.walk(start, followlinks=False):
        dirs.sort(); files.sort()
        for name in files:
            rel=(Path(base)/name).relative_to(IMAGE)
            add(rel)


def archive():
    for name in ('bootclasspath','systemserverclasspath'):
        p=STAGE/('system/etc/keal_vm-'+name+'.list')
        if not p.is_file() or not p.read_text().strip(): raise ValueError('Run actual image derive_classpath before packaging: '+str(p))
        for logical in p.read_text().splitlines():
            if not (STAGE/logical.lstrip('/')).is_file(): raise FileNotFoundError(logical)
    marker=STAGE/'boot-runtime-version.txt';marker.write_text(VERSION+'\n')
    files=sorted(p for p in STAGE.rglob('*') if p.is_file())
    size=sum(p.stat().st_size for p in files)
    asset=ROOT/'host-app/src/main/assets/boot-rootfs.tar.gz';temporary=Path(str(asset)+'.tmp')
    with temporary.open('wb') as raw,gzip.GzipFile(fileobj=raw,mode='wb',compresslevel=3,mtime=0) as gz,tarfile.open(fileobj=gz,mode='w|',format=tarfile.USTAR_FORMAT) as tar:
        for p in files:
            info=tar.gettarinfo(str(p),arcname=str(p.relative_to(STAGE)))
            if not info.isfile(): raise ValueError('Only regular image files are packaged')
            info.uid=info.gid=0;info.uname=info.gname='';info.mtime=0
            with p.open('rb') as stream:tar.addfile(info,stream)
    os.replace(temporary,asset)
    metadata={'version':VERSION,'files':len(files),'unpacked_bytes':size,'archive_bytes':asset.stat().st_size,'sha256':hashlib.sha256(asset.read_bytes()).hexdigest(),'format':'ustar regular files only; streaming extraction required'}
    (ROOT/'host-app/src/main/assets/boot-runtime.properties').write_text('version='+VERSION+'\nunpacked.bytes='+str(size)+'\narchive.bytes='+str(asset.stat().st_size)+'\narchive.sha256='+metadata['sha256']+'\n')
    (ROOT/'diagnostics/full-boot-20261201').mkdir(parents=True,exist_ok=True)
    (ROOT/'diagnostics/full-boot-20261201/package.json').write_text(json.dumps(metadata,indent=2))
    print(json.dumps(metadata,indent=2))


def main():
    p=argparse.ArgumentParser();p.add_argument('--archive',action='store_true');args=p.parse_args()
    if args.archive:return archive()
    STAGE.mkdir(parents=True,exist_ok=True)
    for relative in ('system/lib64','system/framework','system/etc','system/fonts',
                     'system/product/etc','system/product/fonts','system/product/framework',
                     'system/system_ext/etc','system/system_ext/framework','vendor/etc'):
        copy_tree(relative)
    for apex in sorted((IMAGE/'apex').iterdir()):
        if not apex.is_dir() or '@' in apex.name:continue
        for sub in ('lib64','javalib','etc'):copy_tree(str(apex.relative_to(IMAGE)/sub))
        for name in ('apex_manifest.pb','apex_manifest.json'):
            if (apex/name).is_file():add(str(apex.relative_to(IMAGE)/name))
    for relative in ('system/bin/app_process64','apex/com.android.sdkext/bin/derive_classpath'):
        add(relative)
    manifest=ROOT/'build-assets/artpack/system/etc/keal_vm-properties.files'
    if not manifest.is_file():raise FileNotFoundError(manifest)
    dest=STAGE/'system/etc/keal_vm-properties.files';dest.parent.mkdir(parents=True,exist_ok=True);shutil.copy2(manifest,dest)
    for relative in manifest.read_text().splitlines():
        if relative and not relative.startswith('#'):add(relative)
    # Explicit launch-profile override, not an image-identity fabrication.
    # AndroidRuntime otherwise appends the image's usejit=true after -Xint.
    override=STAGE/'system/etc/keal_vm-boot-overrides.prop'
    override.write_text('# Full-bootstrap interpreter profile; original image files remain unchanged.\ndalvik.vm.usejit=false\n')
    dest.write_text(dest.read_text()+'system/etc/keal_vm-boot-overrides.prop\n')
    for rel in ('data/system/environ','data/dalvik-cache','data/resource-cache','data/local/tmp','data/misc','dev/socket'):
        (STAGE/rel).mkdir(parents=True,exist_ok=True)
    libraries=['/system/lib64','/apex/com.android.runtime/lib64/bionic','/apex/com.android.art/lib64','/system/lib64/bootstrap']
    for p in sorted((STAGE/'apex').glob('*/lib64')):
        logical='/'+str(p.relative_to(STAGE))
        if logical not in libraries:libraries.append(logical)
    (STAGE/'system/etc/keal_vm-boot-libraries.list').write_text('\n'.join(libraries)+'\n')
    print('Staged independent boot root:',STAGE,flush=True)
    print('Files:',sum(1 for p in STAGE.rglob('*') if p.is_file()),flush=True)

if __name__=='__main__':main()
