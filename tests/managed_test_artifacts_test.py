#!/usr/bin/env python3
from pathlib import Path
import hashlib,json,sys,tempfile,unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from managed_test_artifacts import archive_installer_fixture,trim_archived_installer_inputs
class Retention(unittest.TestCase):
 def test_logs_hashes_and_inputs(self):
  with tempfile.TemporaryDirectory() as temp:
   d=Path(temp);source=d/'production-apex-installer';source.mkdir();(source/'signed-production-input.apk').write_bytes(b'copied signed package');(source/'apex-supplement.tar.gz').write_bytes(b'original supplemental copy');(source/'result.json').write_text('{"returncode":0}');(source/'installer-probe.stderr').write_bytes(b'original crash/failure evidence');(source/'probe.c').write_text('/* diagnostic source */')
   r=archive_installer_fixture(source,d/'run-history');a=Path(r['archived_fixture']);self.assertFalse(source.exists());self.assertEqual(r['copied_inputs_removed'],2);self.assertEqual((a/'installer-probe.stderr').read_bytes(),b'original crash/failure evidence');self.assertEqual((a/'result.json').read_text(),'{"returncode":0}');self.assertTrue((a/'probe.c').is_file());records=json.loads((a/'retired-inputs.json').read_text())['inputs'];self.assertEqual(len(records),2);self.assertEqual(records[0]['sha256'],hashlib.sha256(b'copied signed package').hexdigest());self.assertTrue(all(not (a/x['name']).exists() for x in records));second=trim_archived_installer_inputs(a);self.assertEqual(second['retired_bytes'],0);self.assertEqual(len(json.loads((a/'retired-inputs.json').read_text())['inputs']),2)
 def test_symlink_input_rejected_without_deletion(self):
  with tempfile.TemporaryDirectory() as temp:
   d=Path(temp);source=d/'fixture';source.mkdir();protected=d/'outside.apk';protected.write_bytes(b'must remain');(source/'signed-production-input.apk').symlink_to(protected)
   with self.assertRaises(ValueError):archive_installer_fixture(source,d/'history')
   self.assertTrue(source.is_dir());self.assertEqual(protected.read_bytes(),b'must remain')
 def test_symlink_history_rejected(self):
  with tempfile.TemporaryDirectory() as temp:
   d=Path(temp);source=d/'fixture';source.mkdir();(d/'real').mkdir();(d/'history').symlink_to(d/'real',target_is_directory=True)
   with self.assertRaises(ValueError):archive_installer_fixture(source,d/'history')
   self.assertTrue(source.is_dir())
 def test_pending_manifest_fail_closed(self):
  with tempfile.TemporaryDirectory() as temp:
   d=Path(temp);(d/'signed-production-input.apk').write_bytes(b'keep until manifest persisted');(d/'retired-inputs.pending').write_text('already exists')
   with self.assertRaises(ValueError):trim_archived_installer_inputs(d)
   self.assertTrue((d/'signed-production-input.apk').is_file())
if __name__=='__main__':unittest.main(verbosity=2)
