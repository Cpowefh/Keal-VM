#!/usr/bin/env python3
"""Check the shipped vector-only launcher against the canonical double-window SVG."""
from pathlib import Path
import hashlib
import json
import unittest
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
RES = ROOT / 'host-app/src/main/res'
A = '{http://schemas.android.com/apk/res/android}'


class IconTest(unittest.TestCase):
    def setUp(self):
        self.svg = ET.parse(ROOT / 'host-app/artwork/launcher.svg').getroot()
        self.group = self.svg.find('{*}g')
        self.geometry = [p.attrib['d'] for p in self.group.findall('{*}path')]
        self.assertEqual(len(self.geometry), 2)

    def check_vector(self, relative, color, fallback=False):
        v = ET.parse(RES / relative).getroot()
        self.assertEqual(v.tag, 'vector')
        for dim in ('Width', 'Height'):
            self.assertEqual(v.attrib[A + 'viewport' + dim], '108')
            self.assertEqual(v.attrib[A + dim.lower()], '108dp')
        paths = list(v)
        self.assertTrue(all(p.tag == 'path' for p in paths))
        if fallback:
            self.assertEqual(paths.pop(0).attrib, {A+'fillColor': '#FFFFFF', A+'pathData': 'M0,0H108V108H0Z'})
        self.assertEqual([p.attrib[A+'pathData'] for p in paths], self.geometry)
        for path in paths:
            self.assertNotIn(A+'fillColor', path.attrib)
            self.assertEqual(path.attrib[A+'strokeColor'], color)
            self.assertEqual(path.attrib[A+'strokeWidth'], self.group.attrib['stroke-width'])
            self.assertEqual(path.attrib[A+'strokeLineCap'], 'round')
            self.assertEqual(path.attrib[A+'strokeLineJoin'], 'round')

    def test_foreground(self):
        self.check_vector('drawable/ic_launcher_foreground.xml', self.group.attrib['stroke'])

    def test_themed_geometry(self):
        self.check_vector('drawable/ic_launcher_monochrome.xml', '#000000')

    def test_fallback(self):
        self.check_vector('mipmap-anydpi/ic_launcher.xml', self.group.attrib['stroke'], fallback=True)

    def test_adaptive_layers(self):
        for api in (26, 33):
            root = ET.parse(RES / f'mipmap-anydpi-v{api}/ic_launcher.xml').getroot()
            self.assertEqual(root.tag, 'adaptive-icon')
            expected = [('background', '@android:color/white'), ('foreground', '@drawable/ic_launcher_foreground')]
            if api == 33:
                expected.append(('monochrome', '@drawable/ic_launcher_monochrome'))
            self.assertEqual([(x.tag, x.attrib[A+'drawable']) for x in root], expected)

    def test_manifest_and_generation_hashes(self):
        app = ET.parse(ROOT / 'host-app/src/main/AndroidManifest.xml').getroot().find('application')
        for attr in ('icon', 'roundIcon'):
            self.assertEqual(app.attrib[A+attr], '@mipmap/ic_launcher')
        meta = json.loads((ROOT / 'host-app/artwork/launcher-generation.json').read_text())
        self.assertEqual(meta['source'], 'host-app/artwork/launcher.svg')
        self.assertEqual(meta['renderer'], 'Android VectorDrawable')
        self.assertEqual(len(meta['outputs']), 5)
        self.assertEqual(set(meta['outputs']), {p.relative_to(ROOT).as_posix() for p in RES.rglob('ic_launcher*') if p.is_file()})
        for rel, expected in {meta['source']: meta['source_sha256'], **meta['outputs']}.items():
            self.assertEqual(hashlib.sha256((ROOT / rel).read_bytes()).hexdigest(), expected)


if __name__ == '__main__':
    unittest.main(verbosity=2)
