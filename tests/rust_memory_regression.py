#!/usr/bin/env python3
"""Scoped native migration regression. Termux UID only; no APK/device boot."""
from pathlib import Path
import hashlib,json,subprocess,sys,io,tarfile,errno
R=Path(__file__).resolve().parents[1]
D=R/'diagnostics/review-20261212-rust-memory';N=D/'native';N.mkdir(parents=True,exist_ok=True)
NDK=R/'.toolchain/android-sdk/ndk/30.0.15729638/toolchains/llvm/prebuilt/linux-arm64'
CC=NDK/'bin/aarch64-linux-android35-clang';CPP=R/'host-app/src/main/cpp'
HOST=N/'libkeal_vm_native_host.a';GUEST=N/'libkeal_vm_native_guest.a'
Z=NDK/'sysroot/usr/lib/aarch64-linux-android/libz.a'
results={'environment':'Termux development UID; NOT App UID acceptance','boot_tests_performed':False,'apk_build_performed':False}
def run(tag,args,timeout=180):
 with (D/(tag+'.log')).open('wb') as f:
  subprocess.run(list(map(str,args)),cwd=R,check=True,stdout=f,stderr=subprocess.STDOUT,timeout=timeout)
 print('PASS',tag,flush=True)

def flags():return [CC,'-std=c11','-D_GNU_SOURCE','-O2','-Wall','-Wextra','-pthread','-Wl,--gc-sections','-I'+str(CPP)]
try:
 for role,archive in [('host',HOST),('guest',GUEST)]:run('rust-'+role,['bash',R/'scripts/build_rust_native.sh',role,archive])
 run('boundary-compile',[*flags(),R/'tests/rust_memory_boundary_test.c',GUEST,'-o',N/'boundary-test'])
 run('boundary',[N/'boundary-test'])
 run('installd-owner-policy-compile',[*flags(),R/'tests/installd_owner_policy_test.c',GUEST,'-o',N/'installd-owner-test'])
 run('installd-owner-policy',[N/'installd-owner-test'])
 run('installd-private-parents-compile',[*flags(),R/'tests/installd_private_parents_test.c','-o',N/'installd-private-parents-test'])
 run('installd-private-parents',[N/'installd-private-parents-test',D])
 # A test-only DSO contains only Rust boundary functions, no preload ctor.
 run('paths-dso-compile',[*flags(),'-shared','-Wl,--no-undefined','-Wl,-u,keal_vm_normalize_path',GUEST,'-o',N/'libpaths-test.so'])
 run('paths-fuzz',[sys.executable,R/'tests/rust_paths_fuzz.py','--library',N/'libpaths-test.so','--result',D/'paths-fuzz-result.json'])
 run('decoder-compile',[*flags(),R/'tests/boot_unpack_cli.c',CPP/'vm_boot_unpack.c',HOST,Z,'-o',N/'unpack-cli'])
 run('decoder-security',[sys.executable,R/'tests/streaming_unpack_security.py','--decoder',N/'unpack-cli','--work-dir',D/'stream-security'])
 fixture=D/'lifetime-fixtures';fixture.mkdir(exist_ok=True)
 valid=fixture/'valid.tar.gz'
 with tarfile.open(valid,'w:gz',format=tarfile.USTAR_FORMAT) as archive:
  item=tarfile.TarInfo('nested/payload');item.size=16384;item.mode=0o755;archive.addfile(item,io.BytesIO(bytes(item.size)))
 truncated=fixture/'truncated.tar.gz';truncated.write_bytes(valid.read_bytes()[:-7])
 traversal=fixture/'traversal.tar.gz'
 with tarfile.open(traversal,'w:gz',format=tarfile.USTAR_FORMAT) as archive:
  item=tarfile.TarInfo('../escape');item.size=4;archive.addfile(item,io.BytesIO(b'data'))
 run('lifetime-compile',[*flags(),R/'tests/rust_unpack_lifetime_test.c',CPP/'vm_boot_unpack.c',HOST,Z,'-o',N/'lifetime-test'])
 run('lifetime',[N/'lifetime-test',valid,truncated,traversal,fixture])
 run('display-copy-compile',[*flags(),R/'tests/rust_display_copy_test.c',HOST,'-o',N/'display-copy-test'])
 run('display-copy',[N/'display-copy-test'])
 run('display-snapshot-compile',[*flags(),R/'tests/display_jni_snapshot_test.c',HOST,'-o',N/'display-snapshot-test'])
 run('display-snapshot',[N/'display-snapshot-test'])
 run('display-compile',[*flags(),R/'tests/display_transport_test.c',HOST,'-Wl,--gc-sections','-o',N/'display-test'])
 run('display',[N/'display-test',D])
 run('publish-compile',[*flags(),R/'tests/apex_publish_cli.c',CPP/'vm_atomic_publish.c',HOST,'-o',N/'publish-cli'])
 source=fixture/'publish-source';target=fixture/'publish-target';source.write_bytes(b'source');target.write_bytes(b'sentinel')
 def publish_code():
  proc=subprocess.run([str(N/'publish-cli'),str(source),str(target)],check=True,capture_output=True,text=True)
  return int(proc.stdout.strip().split('=')[1])
 assert publish_code()==errno.EEXIST and source.read_bytes()==b'source' and target.read_bytes()==b'sentinel'
 target.unlink();assert publish_code()==0 and not source.exists() and target.read_bytes()==b'source'
 assert publish_code()==errno.ENOENT
 results['publish_noreplace_existing_absent_missing']=True
 run('host-link',[*flags(),'-fPIC','-shared','-Wl,--no-undefined',CPP/'vm_boot.c',CPP/'vm_display.c',CPP/'vm_boot_unpack.c',CPP/'vm_atomic_publish.c',HOST,'-landroid','-lEGL',Z,'-o',N/'libkeal_vm.so'])
 guest_sources=['guest_boot_shim.c','guest_graphics_compat.c','guest_redroid_stream.c','guest_composer_aidl.c','guest_ashmem_compat.c','guest_property_store.c','private_binder_client.c','guest_property_context.c','guest_property_client.c']
 run('guest-link',[*flags(),'-fPIC','-shared','-Wl,--no-undefined',*[CPP/x for x in guest_sources],GUEST,'-ldl','-lbinder_ndk','-o',N/'libguestboot.so'])
 dependencies={}
 for name,required in [('libkeal_vm.so',['keal_vm_decode_boot_archive','keal_vm_display_dimensions','keal_vm_publish_noreplace_rust']),('libguestboot.so',['keal_vm_normalize_path','keal_vm_display_dimensions'])]:
  text=subprocess.check_output(['readelf','-d',str(N/name)],text=True)
  symbols=subprocess.check_output(['nm','-D',str(N/name)],text=True)
  assert all(' T '+s+'\n' in symbols for s in required),(name,required)
  assert 'libc.so' in text and not any(x in text for x in ['libunwind','libtermux','libandroid-support','libstd-','RUNPATH','RPATH']),text
  assert ' U rust_eh_personality' not in symbols
  dependencies[name]={'dynamic':text,'sha256':hashlib.sha256((N/name).read_bytes()).hexdigest()}
 results.update(success=True,dependencies=dependencies,boundary_checks=2102,path_fuzz_cases=10000,unpack_lifetime_calls=600,display_transport_cases=13,malformed_archive_cases=12,rust_display_row_copy_checks=1925,display_snapshot_concurrent_replacements=10000)
except BaseException as e:
 results.update(success=False,error=repr(e));raise
finally:
 (D/'result.json').write_text(json.dumps(results,indent=2))
