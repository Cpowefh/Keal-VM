#!/usr/bin/env python3
"""Conservative cleanup selection; fake project only, never live artifacts."""
from pathlib import Path
import importlib.util,tempfile,unittest
r=Path(__file__).resolve().parents[1]
spec=importlib.util.spec_from_file_location('cleanup_under_test',r/'scripts/clean_diagnostics.py');m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
REMOVE='diagnostics/review-20261206-thread-isolation/baseline-v25-internal.apk'
KEEP='diagnostics/review-20261206-graphics/baseline-v26-graphics.apk'
class CleanupSelection(unittest.TestCase):
 def setUp(self):
  self.temp=tempfile.TemporaryDirectory();self.root=Path(self.temp.name)/'Keal-VM';self.root.mkdir();self.original=m.ROOT;m.ROOT=self.root
 def tearDown(self):m.ROOT=self.original;self.temp.cleanup()
 def file(self,path,data):
  p=self.root/path;p.parent.mkdir(parents=True,exist_ok=True);p.write_bytes(data);return p
 def plan(self):return dict((str(p),reason) for p,reason in m.selected())
 def test_only_byte_identical_old_copy_is_selected(self):
  self.file(REMOVE,b'same exact APK bytes');kept=self.file(KEEP,b'same exact APK bytes');self.assertIn(REMOVE,self.plan());self.assertNotIn(KEEP,self.plan());self.assertTrue(kept.exists())
 def test_same_size_different_bytes_are_not_duplicates(self):
  self.file(REMOVE,b'original-unique');self.file(KEEP,b'different-bytes');self.assertEqual(len(b'original-unique'),len(b'different-bytes'));self.assertNotIn(REMOVE,self.plan())
 def test_candidate_symlink_rejected(self):
  protected=self.file('outside.apk',b'preserve');self.file(KEEP,b'preserve');p=self.root/REMOVE;p.parent.mkdir(parents=True,exist_ok=True);p.symlink_to(protected)
  with self.assertRaises(AssertionError):self.plan()
  self.assertEqual(protected.read_bytes(),b'preserve')
 def test_symlink_ancestor_rejected(self):
  actual=self.root/'actual';actual.mkdir();(self.root/'diagnostics').symlink_to(actual,target_is_directory=True)
  with self.assertRaises(AssertionError):self.plan()
 def test_handwritten_sources_logs_keys_and_unique_apks_preserved(self):
  for path in ['host-app/src/main/cpp/main.c','.keys/debug.keystore','diagnostics/review-20261205-continue/dex/notes.py','diagnostics/review-20261205-continue/dex/source.java','diagnostics/review-20261205-continue/dex/original.log','diagnostics/review-20261205-continue/dex/result.json','diagnostics/unique-old.apk']:
   self.file(path,b'irreplaceable')
  self.file('diagnostics/review-20261205-continue/dex/framework3.dump',b'generated disassembly')
  self.assertEqual(set(self.plan()),{'diagnostics/review-20261205-continue/dex/framework3.dump'})
 def test_final_signed_apk_is_not_a_signing_intermediate(self):
  self.file('build-manual/Keal-VM-signed.apk',b'preserve');self.file('build-manual/apk/Keal-VM.apk',b'intermediate');self.file('build-manual/apk/keal_vm-unaligned.apk',b'intermediate')
  self.assertEqual(set(self.plan()),{'build-manual/apk/Keal-VM.apk','build-manual/apk/keal_vm-unaligned.apk'})
if __name__=='__main__':unittest.main(verbosity=2)
