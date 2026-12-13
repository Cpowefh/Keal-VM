#!/usr/bin/env python3
"""Verify immutable additive APK payload against original image; no boot claim."""
from pathlib import Path
import hashlib,json,tarfile,unittest
ROOT=Path(__file__).resolve().parents[1];ASSETS=ROOT/'host-app/src/main/assets';IMAGE=ROOT/'redroid15/fullroot'
def sha(path):
 with path.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
class OriginalAppsTest(unittest.TestCase):
 @classmethod
 def setUpClass(cls):
  cls.props=dict(line.split('=',1) for line in (ASSETS/'guest-apps-runtime.properties').read_text().splitlines() if '=' in line);cls.manifest=json.loads((ASSETS/'guest-apps-manifest.json').read_text());cls.files={x['path']:x for x in cls.manifest['files']}
 def test_metadata_and_hashes(self):
  self.assertEqual(self.props['version'],'20261206-guest-apps-v1');self.assertEqual(sha(ASSETS/'guest-apps-manifest.json'),self.props['manifest.sha256']);self.assertEqual(sha(ASSETS/'guest-apps.tar.gz'),self.props['archive.sha256']);self.assertEqual((ASSETS/'guest-apps.tar.gz').stat().st_size,int(self.props['archive.bytes']));self.assertEqual(len(self.files),int(self.props['files.count']));self.assertEqual(len(self.files),len(self.manifest['files']))
 def test_original_required_home_installer_and_systemui_present(self):
  for name in ['system/priv-app/PackageInstaller/PackageInstaller.apk','system/system_ext/priv-app/Launcher3QuickStep/Launcher3QuickStep.apk','system/system_ext/priv-app/SystemUI/SystemUI.apk']:self.assertIn(name,self.files)
  self.assertTrue(any(p.endswith('/PermissionController.apk') for p in self.files));self.assertFalse(any('/webview/' in p for p in self.files))
 def test_archive_members_original_byte_identity_and_safe_modes(self):
  seen=set();unpacked=0
  with tarfile.open(ASSETS/'guest-apps.tar.gz','r|gz') as archive:
   for member in archive:
    self.assertTrue(member.isfile());self.assertFalse(member.name.startswith('/'));self.assertNotIn('..',Path(member.name).parts);self.assertNotIn(member.name,seen);seen.add(member.name)
    item=self.files[member.name];self.assertEqual(member.mode,0o400);self.assertEqual(member.size,item['bytes']);self.assertEqual(member.mtime,0)
    original=IMAGE/member.name;self.assertTrue(original.is_file());self.assertFalse(original.is_symlink());self.assertEqual(original.stat().st_size,member.size)
    with archive.extractfile(member) as stream:self.assertEqual(hashlib.file_digest(stream,'sha256').hexdigest(),item['sha256'])
    self.assertEqual(sha(original),item['sha256']);unpacked+=member.size
  self.assertEqual(seen,set(self.files));self.assertEqual(unpacked,int(self.props['unpacked.bytes']))
 def test_no_package_database_or_privileged_ownership_materialization(self):
  for path in self.files:self.assertTrue(path.endswith('.apk'));self.assertFalse(path.startswith('data/'))
if __name__=='__main__':unittest.main(verbosity=2)
