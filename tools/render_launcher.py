#!/usr/bin/env python3
"""Generate vector-only adaptive, monochrome and fallback icons from the double-window SVG."""
from pathlib import Path
import hashlib, json, xml.etree.ElementTree as ET
R = Path(__file__).resolve().parents[1]
art = R / 'host-app/artwork/launcher.svg'
res = R / 'host-app/src/main/res'
svg = ET.parse(art).getroot()
g = svg.find('{*}g')
ns = 'http://schemas.android.com/apk/res/android'
outputs = {}

def write(name, text):
    p = res / name
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text(text + '\n')
    outputs[str(p.relative_to(R))] = hashlib.sha256(p.read_bytes()).hexdigest()

def vector(mono=False, fallback=False):
    color = '#000000' if mono else g.attrib['stroke']
    width = g.attrib['stroke-width']
    lines = [f'<vector xmlns:android="{ns}" android:width="108dp" android:height="108dp"',
             '    android:viewportWidth="108" android:viewportHeight="108">']
    if fallback:
        lines.append('    <path android:fillColor="#FFFFFF" android:pathData="M0,0H108V108H0Z"/>')
    for path in g.findall('{*}path'):
        lines += [f'    <path android:strokeColor="{color}" android:strokeWidth="{width}"',
                  '        android:strokeLineCap="round" android:strokeLineJoin="round"',
                  '        android:pathData="' + path.attrib['d'] + '"/>']
    return '\n'.join(lines + ['</vector>'])

write('drawable/ic_launcher_foreground.xml',vector())
write('drawable/ic_launcher_monochrome.xml',vector(mono=True))
write('mipmap-anydpi/ic_launcher.xml',vector(fallback=True))
for api in (26,33):
    mono = '    <monochrome android:drawable="@drawable/ic_launcher_monochrome"/>\n' if api==33 else ''
    write(f'mipmap-anydpi-v{api}/ic_launcher.xml',f'''<adaptive-icon xmlns:android="{ns}">
    <background android:drawable="@android:color/white"/>
    <foreground android:drawable="@drawable/ic_launcher_foreground"/>
{mono}</adaptive-icon>''')
meta = dict(source=str(art.relative_to(R)),source_sha256=hashlib.sha256(art.read_bytes()).hexdigest(),
            renderer='Android VectorDrawable',outputs=outputs)
(art.parent/'launcher-generation.json').write_text(json.dumps(meta,indent=2)+'\n')
