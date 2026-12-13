#!/usr/bin/env python3
"""Read Binder/AIDL class metadata from the actual pinned guest DEX."""
import json,struct,zipfile
from pathlib import Path
from inspect_clock_dex import Dex
r=Path(__file__).resolve().parents[1];jar=r/'redroid15/fullroot/system/framework/framework.jar'
targets={'Landroid/os/IServiceManager$Stub;','Landroid/os/ServiceWithMetadata;','Landroid/os/IServiceCallback$Stub;','Landroid/os/IServiceManager$Stub$Proxy;','Landroid/os/IServiceManager;','Landroid/os/Service;','Landroid/os/Service$Tag;'}
result={}
with zipfile.ZipFile(jar) as z:
 for name in z.namelist():
  if not(name.startswith('classes') and name.endswith('.dex')):continue
  d=Dex(z.read(name))
  for i in range(d.class_count):
   off=d.class_off+32*i;klass=d.typ(d.u32(off))
   if klass not in targets:continue
   p=d.u32(off+24);counts=[]
   for _ in range(4):n,p=d.uleb(p);counts.append(n)
   fields=[];field_off=d.u32(84)
   for group in counts[:2]:
    idx=0
    for _ in range(group):
     delta,p=d.uleb(p);idx+=delta;flags,p=d.uleb(p);f=field_off+8*idx
     fields.append({'name':d.string(d.u32(f+4)),'type':d.typ(d.u16(f+2)),'flags':flags})
   values=[];v=d.u32(off+28)
   if v:
    n,v=d.uleb(v)
    for _ in range(n):
     h=d.data[v];v+=1;kind=h&31;size=(h>>5)+1
     if kind in (0x1e,0x1f):value=None if kind==0x1e else h>>5
     else:
      value=int.from_bytes(d.data[v:v+size],'little',signed=kind in [0,2,4,6]);v+=size
      if kind==0x17:value=d.string(value)
     values.append(value)
   for field,value in zip(fields[:counts[0]],values):field['value']=value
   methods=[]
   for count in counts[2:]:
    idx=0
    for _ in range(count):
     delta,p=d.uleb(p);idx+=delta;flags,p=d.uleb(p);code,p=d.uleb(p)
     m=d.method_off+8*idx;proto=d.proto_off+d.u16(m+2)*12;params=d.u32(proto+8)
     args=[] if not params else [d.typ(d.u16(params+4+2*k)) for k in range(d.u32(params))]
     methods.append({'name':d.string(d.u32(m+4)),'signature':'('+''.join(args)+')'+d.typ(d.u32(proto+4)),'code_off':code})
   result[klass]={'dex':name,'fields':fields,'methods':methods}
print(json.dumps(result,indent=2))
