#!/usr/bin/env python3
"""Validate generated PNG pixels, density sizes, adaptive masks and themed icon.
These are artwork/resource tests, never evidence of Android guest readiness.
"""
from pathlib import Path
import hashlib,json,math,struct,unittest,xml.etree.ElementTree as ET,zlib
ROOT=Path(__file__).resolve().parents[1];RES=ROOT/'host-app/src/main/res'
def read_png(path):
 raw=path.read_bytes();assert raw[:8]==b'\x89PNG\r\n\x1a\n';at=8;data=b'';w=h=None
 while at<len(raw):
  n=struct.unpack('>I',raw[at:at+4])[0];tag=raw[at+4:at+8];v=raw[at+8:at+8+n];crc=struct.unpack('>I',raw[at+8+n:at+12+n])[0];assert zlib.crc32(tag+v)&0xffffffff==crc
  if tag==b'IHDR':w,h,depth,color,compression,filtering,interlace=struct.unpack('>2I5B',v);assert (depth,color,compression,filtering,interlace)==(8,6,0,0,0)
  if tag==b'IDAT':data+=v
  at+=12+n
 decoded=zlib.decompress(data);stride=w*4;assert len(decoded)==(stride+1)*h;pixels=bytearray()
 for row in range(h):assert decoded[row*(stride+1)]==0;pixels+=decoded[row*(stride+1)+1:(row+1)*(stride+1)]
 return w,h,pixels
class IconTest(unittest.TestCase):
 def test_density_sizes_and_transparent_round_corners(self):
  for density,size in [('mdpi',48),('hdpi',72),('xhdpi',96),('xxhdpi',144),('xxxhdpi',192)]:
   w,h,data=read_png(RES/f'mipmap-{density}/ic_launcher.png');self.assertEqual((w,h),(size,size));self.assertEqual(data[3],0);self.assertEqual(data[((h//2)*w+w//2)*4+3],255)
 def test_full_bleed_background_no_legacy_mask(self):
  w,h,data=read_png(RES/'drawable-nodpi/ic_launcher_background.png');self.assertEqual((w,h),(512,512));self.assertEqual(set(data[3::4]),{255});self.assertNotEqual(data[:3],data[-4:-1]);self.assertFalse((RES/'drawable/ic_launcher_background.xml').exists())
 def test_foreground_safe_circle_and_no_color_rectangle(self):
  w,h,data=read_png(RES/'drawable-nodpi/ic_launcher_foreground.png');self.assertEqual(data[3],0);self.assertEqual(data[-1],0);glyph=[]
  for y in range(h):
   for x in range(w):
    k=(y*w+x)*4
    if data[k+3]>250 and min(data[k:k+3])>230:glyph.append((x,y))
  self.assertGreater(len(glyph),18000);self.assertTrue(all(math.hypot(x+0.5-256,y+0.5-256)<512*66/108/2 for x,y in glyph),'white glyph must fit Android adaptive safe circle')
 def test_themed_icon_is_geometry_only(self):
  ns={'a':'http://schemas.android.com/apk/res/android'};v=ET.parse(RES/'drawable/ic_launcher_monochrome.xml');self.assertEqual(len(v.findall('.//path')),3);self.assertEqual(len(v.findall('.//rect')),0)
  themed=ET.parse(RES/'mipmap-anydpi-v33/ic_launcher.xml');self.assertEqual(themed.find('monochrome').attrib['{'+ns['a']+'}drawable'],'@drawable/ic_launcher_monochrome')
 def test_manifest_points_to_launcher_and_generation_hashes(self):
  manifest=ET.parse(ROOT/'host-app/src/main/AndroidManifest.xml');app=manifest.find('application');self.assertEqual(app.attrib['{http://schemas.android.com/apk/res/android}icon'],'@mipmap/ic_launcher')
  meta=json.loads((ROOT/'host-app/artwork/launcher-generation.json').read_text());self.assertEqual(hashlib.sha256((ROOT/meta['source']).read_bytes()).hexdigest(),meta['source_sha256'])
  for path,expected in meta['outputs'].items():self.assertEqual(hashlib.sha256((ROOT/path).read_bytes()).hexdigest(),expected)
if __name__=='__main__':unittest.main(verbosity=2)
