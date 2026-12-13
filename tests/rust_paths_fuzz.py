#!/usr/bin/env python3
"""Seeded ABI differential/canary tests of the Rust paths-only test DSO."""
import argparse,ctypes,errno,json,random
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--library',type=Path,required=True);p.add_argument('--result',type=Path,required=True);a=p.parse_args()
lib=ctypes.CDLL(str(a.library.resolve()),use_errno=True)
f=lib.keal_vm_normalize_path;f.argtypes=[ctypes.c_void_p,ctypes.c_size_t,ctypes.c_void_p,ctypes.c_size_t];f.restype=ctypes.c_int
rng=random.Random(20261212)
def reference(path,cap):
 if not path.startswith(b'/'):return -1,errno.EINVAL,None
 if cap<2:return -1,errno.ENAMETOOLONG,None
 parts=[]
 for part in path.split(b'/'):
  if part in [b'',b'.']:continue
  if part==b'..':
   if not parts:return -1,errno.EACCES,None
   parts.pop()
  else:
   if b'\0' in part:return -1,errno.EINVAL,None
   candidate=b'/'+b'/'.join(parts+[part])
   if len(candidate)+1>cap:return -1,errno.ENAMETOOLONG,None
   parts.append(part)
 return 0,0,b'/'+b'/'.join(parts)
for case in range(10000):
 parts=[rng.choice([b'alpha',b'.',b'..',b'',b'long-name'*8,b'\xff\x80',b'x']) for _ in range(rng.randrange(15))]
 path=(b'/' if rng.randrange(8) else b'')+b'/'.join(parts)
 cap=rng.randrange(200)
 raw=(ctypes.c_ubyte*(cap+32))(*([0xa5]*(cap+32)));address=ctypes.addressof(raw)+16
 source=ctypes.create_string_buffer(path)
 ctypes.set_errno(0);actual=f(source,len(path),address,cap);error=ctypes.get_errno()
 expected,expected_error,expected_path=reference(path,cap)
 assert actual==expected,(case,path,cap,actual,expected)
 if expected:assert error==expected_error,(case,path,cap,error,expected_error)
 else:assert ctypes.string_at(address)==expected_path,(case,path,cap,ctypes.string_at(address),expected_path)
 assert bytes(raw[:16])==bytes([0xa5])*16 and bytes(raw[cap+16:])==bytes([0xa5])*16,(case,'out-of-bounds')
a.result.write_text(json.dumps({'cases':10000,'seed':20261212,'success':True,'scope':'Rust C ABI test library, development UID only'},indent=2))
print('RUST_PATHS_FUZZ_OK cases=10000 seed=20261212 output_canaries_preserved=yes reference_match=yes')
