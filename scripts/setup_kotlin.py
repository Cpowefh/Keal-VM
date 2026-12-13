#!/usr/bin/env python3
"""Pinned JVM Kotlin compiler for the manual, offline-after-setup build.
No Gradle/plugin resolution or native host execution tool is needed.
Each downloaded artifact is checked against the repository SHA-256 sidecar.
"""
from pathlib import Path
import hashlib,urllib.request,os,subprocess
r=Path(__file__).resolve().parents[1];out=r/'.toolchain/kotlin-2.1.20';out.mkdir(parents=True,exist_ok=True)
artifacts=[('org.jetbrains.kotlin','kotlin-compiler-embeddable','2.1.20'),('org.jetbrains.kotlin','kotlin-stdlib','2.1.20'),('org.jetbrains.kotlin','kotlin-stdlib','2.0.21'),('org.jetbrains.kotlin','kotlin-script-runtime','2.1.20'),('org.jetbrains.kotlin','kotlin-reflect','1.6.10'),('org.jetbrains.kotlin','kotlin-daemon-embeddable','2.1.20'),('org.jetbrains.intellij.deps','trove4j','1.0.20200330'),('org.jetbrains.kotlinx','kotlinx-coroutines-core-jvm','1.8.0'),('org.jetbrains','annotations','13.0')]
for group,name,version in artifacts:
 base='https://repo.maven.apache.org/maven2/'+group.replace('.','/')+'/'+name+'/'+version+'/'+name+'-'+version+'.jar'
 p=out/(name+'-'+version+'.jar')
 try:
  expected=urllib.request.urlopen(base+'.sha256',timeout=30).read().decode().strip().split()[0]
 except Exception:
  # Older Maven artifacts only publish SHA-1. Record both hashes locally.
  expected=None;sha1=urllib.request.urlopen(base+'.sha1',timeout=30).read().decode().strip().split()[0]
 if not p.is_file():
  tmp=p.with_suffix('.download')
  with urllib.request.urlopen(base,timeout=60) as src,tmp.open('wb') as dest:
   while data:=src.read(1048576):dest.write(data)
  tmp.replace(p)
 data=p.read_bytes();actual=hashlib.sha256(data).hexdigest()
 if expected:assert actual==expected,p
 else:assert hashlib.sha1(data).hexdigest()==sha1,p
 p.with_suffix('.jar.sha256').write_text(actual+'\n');print(p.name,actual,flush=True)
subprocess.run(['java','-cp',str(out/'*'),'org.jetbrains.kotlin.cli.jvm.K2JVMCompiler','-version'],check=True)
