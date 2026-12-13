#!/data/data/com.termux/files/usr/bin/python
"""Native Termux frontend + explicit Android NDK sysroot/CRT linking.
Do not use the Termux host driver's implicit RPATH or host library directory in APK DSOs.
"""
from pathlib import Path
import os,subprocess,sys,tempfile
r=Path(__file__).resolve().parents[1]
prefix=Path(os.environ.get('PREFIX','/data/data/com.termux/files/usr'))
ndk=r/'.toolchain/android-sdk/ndk/30.0.15729638/toolchains/llvm/prebuilt/linux-arm64'
sysroot=ndk/'sysroot';api=sysroot/'usr/lib/aarch64-linux-android/35';common=sysroot/'usr/lib/aarch64-linux-android'
clang=prefix/'bin/clang';lld=prefix/'bin/ld.lld'
resource=Path(subprocess.check_output([str(clang),'-print-resource-dir'],text=True).strip())
args=sys.argv[1:]
if args==['--version']:
 print('Keal-VM native Termux Android35 wrapper; NDK30 headers/CRT, native Clang frontend');sys.exit(subprocess.call([str(clang),'--version']))
if not args:raise SystemExit('compiler arguments required')
sources=[];flags=[];link=[];output=None;compile_only=False;i=0
while i<len(args):
 a=args[i]
 if a=='-o':output=args[i+1];i+=2;continue
 if a=='-c':compile_only=True;i+=1;continue
 if a.endswith(('.c','.cc','.cpp','.cxx')):sources.append(a);i+=1;continue
 if a in ['-shared','-pie']:i+=1;continue
 if a in ['-I','-D','-U','-isystem','-include']:flags+=args[i:i+2];i+=2;continue
 if a.startswith(('-l','-L','-Wl,')) or a.endswith(('.a','.o','.so')):
  if a.startswith('-Wl,'):link+=a[4:].split(',')
  else:link.append(a)
  i+=1;continue
 flags.append(a);i+=1
if not output:raise SystemExit('explicit -o required')
base=['--target=aarch64-linux-android35','--sysroot='+str(sysroot),'-nostdinc','-isystem',str(resource/'include'),'-isystem',str(sysroot/'usr/include/aarch64-linux-android'),'-isystem',str(sysroot/'usr/include'),'-fno-signed-char']
with tempfile.TemporaryDirectory(prefix='keal_vm-cc-',dir=os.environ.get('TMPDIR',str(prefix/'tmp'))) as temp:
 objects=[]
 for n,source in enumerate(sources):
  target=output if compile_only else str(Path(temp)/(str(n)+'.o'))
  driver=prefix/'bin/clang++' if source.endswith(('.cpp','.cc','.cxx')) else clang
  subprocess.run([str(driver),*base,*flags,'-c',source,'-o',target],check=True);objects.append(target)
 if compile_only:sys.exit(0)
 shared='-shared' in args
 crt1=api/('crtbegin_so.o' if shared else 'crtbegin_dynamic.o')
 crt2=api/('crtend_so.o' if shared else 'crtend_android.o')
 mode=['-shared','-soname',Path(output).name] if shared else ['-pie','--dynamic-linker','/system/bin/linker64']
 builtins=resource/'lib/linux/libclang_rt.builtins-aarch64-android.a'
 unwind=prefix/'lib/libunwind.a'
 # Android-native LLD intermittently aborts in its parallel worker allocator
 # with tagged-pointer truncation. Use its supported single-worker mode;
 # never retry a failing link or relax undefined-symbol errors.
 command=[str(lld),'--threads=1','-EL','-m','aarch64linux','--fix-cortex-a53-843419','-z','now','-z','relro','-z','max-page-size=16384','--hash-style=gnu','--build-id=sha1','--eh-frame-hdr','--no-undefined',*mode,'-o',output,str(crt1),'-L'+str(api),'-L'+str(common),*objects,*link,'--start-group',str(builtins),str(unwind),'-ldl','-lc','--end-group',str(crt2)]
 subprocess.run(command,check=True)
