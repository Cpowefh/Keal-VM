#!/usr/bin/env python3
"""Offline renderer for Keal-VM geometric SVG; NOT a general SVG engine.
Supersampled analytic round-cap strokes + linear gradient. Three box filters
approximate the SVG Gaussian drop shadow; original user SVG is retained in the source-before archive.
Android adaptive icon lets the launcher mask a full-bleed gradient background.
No application runtime graphics/image or guest-desktop fixture is generated.
"""
from pathlib import Path
import array,hashlib,json,math,struct,zlib,xml.etree.ElementTree as ET
ROOT=Path(__file__).resolve().parents[1];res=ROOT/'host-app/src/main/res'
source=ROOT/'host-app/artwork/launcher.svg';tree=ET.parse(source);ns={'s':'http://www.w3.org/2000/svg'}
# Explicit geometry parser: fail on SVG features we do not render rather than
# silently ignoring design edits. All visual parameters come from this SVG.
import re
paths=tree.findall('.//s:g/s:path',ns);segments=[]
for path in paths:
 match=re.fullmatch(r'M ([0-9.]+) ([0-9.]+) L ([0-9.]+) ([0-9.]+)',path.attrib['d']);assert match
 segments.append(tuple(map(float,match.groups())))
assert len(segments)==3
rotation=re.fullmatch(r'rotate\(([-0-9.]+) 256 256\)',tree.find('s:g',ns).attrib['transform']);assert rotation
angle=float(rotation[1]);width=float(tree.find('s:g',ns).attrib['stroke-width']);corner=float(tree.find('s:rect',ns).attrib['rx'])
shadowSpec=tree.find('.//s:feDropShadow',ns).attrib
shadowDy=float(shadowSpec['dy']);sigma=float(shadowSpec['stdDeviation']);shadowAlpha=float(shadowSpec['flood-opacity'])
def rgb(text):return [int(text[i:i+2],16) for i in [1,3,5]]
shadowColor=rgb(shadowSpec['flood-color'])
bgStops=tree.findall('.//s:linearGradient[@id="fullBgGradient"]/s:stop',ns);bgColors=[rgb(x.attrib['stop-color']) for x in bgStops]
glyphStops=tree.findall('.//s:linearGradient[@id="glyphGradient"]/s:stop',ns);glyphColors=[rgb(x.attrib['stop-color']) for x in glyphStops]
light=tree.find('.//s:radialGradient[@id="topLight"]',ns);lightSpec=[float(light.attrib[k].rstrip('%'))/100 for k in ['cx','cy','r']];lightAlpha=float(light.find('s:stop',ns).attrib['stop-opacity'])
SCALE=2;N=512*SCALE;cs=math.cos(math.radians(angle));sn=math.sin(math.radians(angle))
def segment(px,py,x1,y1,x2,y2):
 dx=x2-x1;dy=y2-y1;t=max(0,min(1,((px-x1)*dx+(py-y1)*dy)/(dx*dx+dy*dy)))
 return (px-x1-t*dx)**2+(py-y1-t*dy)**2
mask=bytearray(N*N)
for y in range(N):
 for x in range(N):
  px=(x+.5)/SCALE-256;py=(y+.5)/SCALE-256;px,py=cs*px+sn*py+256,-sn*px+cs*py+256
  if min(segment(px,py,*line) for line in segments)<=(width/2)**2:mask[y*N+x]=255
# local SVG shadow transform rotates its specified offset with the group.
shadow=array.array('f',[0])*(N*N);ox=round(-sn*shadowDy*SCALE);oy=round(cs*shadowDy*SCALE)
for y in range(N):
 for x in range(N):
  xx=x-ox;yy=y-oy
  if 0<=xx<N and 0<=yy<N:shadow[y*N+x]=mask[yy*N+xx]*shadowAlpha
radius=round((math.sqrt(4*(sigma*SCALE)**2+1)-1)/2) # 3 boxes, combined variance sigma^2
for _ in range(3):
 horizontal=array.array('f',[0])*(N*N)
 for y in range(N):
  start=y*N;total=sum(shadow[start:start+radius+1]);den=2*radius+1
  for x in range(N):
   horizontal[start+x]=total/den
   if x-radius>=0:total-=shadow[start+x-radius]
   if x+radius+1<N:total+=shadow[start+x+radius+1]
 vertical=array.array('f',[0])*(N*N)
 for x in range(N):
  total=sum(horizontal[y*N+x] for y in range(radius+1));den=2*radius+1
  for y in range(N):
   vertical[y*N+x]=total/den
   if y-radius>=0:total-=horizontal[(y-radius)*N+x]
   if y+radius+1<N:total+=horizontal[(y+radius+1)*N+x]
 shadow=vertical
legacy=bytearray(512*512*4);foreground=bytearray(len(legacy))
for y in range(512):
 for x in range(512):
  coverage=sum(mask[(y*SCALE+j)*N+x*SCALE+i] for j in range(SCALE) for i in range(SCALE))/(SCALE*SCALE*255)
  sa=sum(shadow[(y*SCALE+j)*N+x*SCALE+i] for j in range(SCALE) for i in range(SCALE))/(SCALE*SCALE*255)
  gt=max(0,min(1,(y-110)/292));glyph=[a+(b-a)*gt for a,b in zip(*glyphColors)]
  alpha=coverage+sa*(1-coverage);fg=[(c*coverage+sc*sa*(1-coverage))/alpha if alpha else 0 for c,sc in zip(glyph,shadowColor)]
  k=(y*512+x)*4;foreground[k:k+4]=bytes([*map(lambda c:round(max(0,min(255,c))),fg),round(alpha*255)])
  dx=max(corner-(x+.5),0,(x+.5)-(512-corner));dy=max(corner-(y+.5),0,(y+.5)-(512-corner));inside=dx*dx+dy*dy<=corner**2
  t=(x+y+1)/1024;bg=[a+(b-a)*t for a,b in zip(*bgColors)]
  lx,ly,lr=lightSpec;wash=lightAlpha*max(0,1-math.hypot((x+.5)/512-lx,(y+.5)/512-ly)/lr)
  bg=[b+(255-b)*wash for b in bg]
  legacy[k:k+4]=bytes([*(round(c*alpha+b*(1-alpha)) for c,b in zip(fg,bg)),255 if inside else 0])
def png(path,data,w,h):
 def chunk(tag,b):return struct.pack('>I',len(b))+tag+b+struct.pack('>I',zlib.crc32(tag+b)&0xffffffff)
 raw=b''.join(b'\0'+data[y*w*4:(y+1)*w*4] for y in range(h));path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>2I5B',w,h,8,6,0,0,0))+chunk(b'IDAT',zlib.compress(raw,9))+chunk(b'IEND',b''))
def resize(data,size):
 # Exact area overlap and premultiplied alpha: avoids uneven strokes at 192px
 # and dark transparent corner fringes on non-blue launcher wallpapers.
 out=bytearray(size*size*4);span=512/size
 for y in range(size):
  ya=y*span;yb=(y+1)*span
  for x in range(size):
   xa=x*span;xb=(x+1)*span;totals=[0.,0.,0.];alpha=0.
   for yy in range(int(ya),min(512,math.ceil(yb))):
    wy=min(yb,yy+1)-max(ya,yy)
    for xx in range(int(xa),min(512,math.ceil(xb))):
     weight=wy*(min(xb,xx+1)-max(xa,xx));k=(yy*512+xx)*4;a=data[k+3]*weight;alpha+=a
     for c in range(3):totals[c]+=data[k+c]*a
   k=(y*size+x)*4;out[k:k+4]=bytes([*(round(v/alpha) if alpha else 0 for v in totals),round(alpha/(span*span))])
 return out
png(ROOT/'host-app/artwork/launcher-preview.png',legacy,512,512)
png(res/'drawable-nodpi/ic_launcher_foreground.png',foreground,512,512)
for density,size in [('mdpi',48),('hdpi',72),('xhdpi',96),('xxhdpi',144),('xxxhdpi',192)]:png(res/f'mipmap-{density}/ic_launcher.png',resize(legacy,size),size,size)
(res/'drawable').mkdir(exist_ok=True)
# A PNG background preserves the same subtle radial lighting on adaptive
# launchers. Full bleed (no rounded corners) leaves masking to the launcher.
background=bytearray(len(legacy))
for y in range(512):
 for x in range(512):
  t=(x+y+1)/1024;bg=[a+(b-a)*t for a,b in zip(*bgColors)];lx,ly,lr=lightSpec
  wash=lightAlpha*max(0,1-math.hypot((x+.5)/512-lx,(y+.5)/512-ly)/lr);k=(y*512+x)*4
  background[k:k+4]=bytes([*(round(b+(255-b)*wash) for b in bg),255])
png(res/'drawable-nodpi/ic_launcher_background.png',background,512,512)
old=res/'drawable/ic_launcher_background.xml'
if old.exists():old.unlink()
(res/'mipmap-anydpi-v26').mkdir(exist_ok=True)
(res/'mipmap-anydpi-v26/ic_launcher.xml').write_text('<adaptive-icon xmlns:android="http://schemas.android.com/apk/res/android"><background android:drawable="@drawable/ic_launcher_background"/><foreground android:drawable="@drawable/ic_launcher_foreground"/></adaptive-icon>\n')
# Android 13 themed icons: geometry only, no colored rectangle or fake mask.
(res/'drawable/ic_launcher_monochrome.xml').write_text('<vector xmlns:android="http://schemas.android.com/apk/res/android" android:width="108dp" android:height="108dp" android:viewportWidth="512" android:viewportHeight="512"><group android:rotation="'+str(angle)+'" android:pivotX="256" android:pivotY="256">'+''.join('<path android:pathData="'+p.attrib['d']+'" android:strokeColor="#FFFFFFFF" android:strokeWidth="'+str(width)+'" android:strokeLineCap="round" android:strokeLineJoin="round" android:fillColor="#00000000"/>' for p in paths)+'</group></vector>\n')
(res/'mipmap-anydpi-v33').mkdir(exist_ok=True)
(res/'mipmap-anydpi-v33/ic_launcher.xml').write_text('<adaptive-icon xmlns:android="http://schemas.android.com/apk/res/android"><background android:drawable="@drawable/ic_launcher_background"/><foreground android:drawable="@drawable/ic_launcher_foreground"/><monochrome android:drawable="@drawable/ic_launcher_monochrome"/></adaptive-icon>\n')
report={'source':'host-app/artwork/launcher.svg','source_sha256':hashlib.sha256(source.read_bytes()).hexdigest(),'renderer':'analytic round-cap strokes 2x supersampling; exact-area premultiplied-alpha downsample; 3-box shadow','legacy_corner_radius':corner,'rotation_degrees':angle,'stroke_width':width,'gradient':[x.attrib['stop-color'] for x in bgStops],'shadow_color':shadowSpec['flood-color'],'shadow_alpha':shadowAlpha,'shadow_sigma':sigma,'radial_top_light':True,'adaptive_full_bleed_background':True,'Android_13_monochrome_icon':True,'outputs':{str(p.relative_to(ROOT)):hashlib.sha256(p.read_bytes()).hexdigest() for p in res.rglob('*') if p.is_file() and 'ic_launcher' in p.name}}
(ROOT/'host-app/artwork/launcher-generation.json').write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report,indent=2))
