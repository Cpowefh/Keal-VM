#!/usr/bin/env python3
"""Source identity consistency; not an installed-application acceptance test."""
from pathlib import Path
import re,sys,unittest,xml.etree.ElementTree as ET
R=Path(__file__).resolve().parents[1];ANDROID='{http://schemas.android.com/apk/res/android}'
sys.path.insert(0,str(R/'scripts'))
from miuix_build import host_identity

class Identity(unittest.TestCase):
 def test_channels(self):
  for channel,wanted in [('Release','keal.vm'),('Preview','keal.vm.preview'),('Beta','keal.vm.beta')]:
   for package in ['keal.vm','keal.vm.preview','keal.vm.beta']:
    cfg=f"namespace 'keal.vm'\napplicationId \"{package}\"\nversionName \"2.1.0-{channel}\"\nversionCode 42"
    if package==wanted:self.assertEqual(host_identity(cfg),('keal.vm',wanted,'2.1.0-'+channel,'42'))
    else:self.assertRaises(ValueError,host_identity,cfg)
 def test_miuix_actions(self):
  host=R/'host-app/src/main/java/keal/vm'
  ui=''.join((host/n).read_text() for n in ['MainActivity.kt','SettingsActivity.kt'])
  self.assertEqual(ui.count('TextButton('),1)
  self.assertIn('modifier.height(height)',ui)
  self.assertIn('ActionHeight = 48.dp',ui)
  self.assertEqual(ui.count('KealButton('),6)
  self.assertNotIn('longVersionCode',ui)
  self.assertNotIn('padStart(',ui)
  self.assertIn('info.versionName.orEmpty()',ui)
 def test_gradle_manifest_and_visible_name(self):
  config=(R/'host-app/build.gradle').read_text()
  self.assertRegex(config,r"namespace\s+['\"]keal\.vm['\"]")
  self.assertEqual(host_identity(config)[0],"keal.vm")
  app=ET.parse(R/'host-app/src/main/AndroidManifest.xml').getroot().find('application')
  self.assertEqual(app.attrib[ANDROID+'label'],'@string/app_name')
  values=ET.parse(R/'host-app/src/main/res/values/strings.xml').getroot()
  self.assertEqual(values.find("string[@name='app_name']").text,'Keal-Vm')
  self.assertEqual({a.attrib[ANDROID+'name'] for a in app.findall('activity')},{'keal.vm.MainActivity','keal.vm.SettingsActivity'})
  self.assertEqual({a.attrib[ANDROID+'authorities'] for a in app.findall('provider')},{'${applicationId}.androidx-startup','${applicationId}.resources.AndroidContextProvider'})
 def test_packages_source_directories_and_bootstrap(self):
  host=R/'host-app/src/main/java/keal/vm';self.assertEqual(len(list(host.glob('*.kt'))),19)
  for p in host.glob('*.kt'):self.assertRegex(p.read_text(),r'^package keal\.vm\s')
  guest=R/'guest-bootstrap/src/keal/vm/guest/KealBootstrap.java'
  self.assertTrue(guest.is_file());self.assertIn('package keal.vm.guest;',guest.read_text());self.assertIn('public final class KealBootstrap',guest.read_text())
  self.assertFalse((R/'host-app/src/main/java/dev').exists())
  self.assertFalse((R/'guest-bootstrap/src/dev').exists())
 def test_native_entrypoints_and_loading(self):
  host=R/'host-app/src/main/java/keal/vm';controller=(host/'RunController.kt').read_text()
  self.assertIn('System.loadLibrary("keal_vm")',controller)
  source=(host/'GuestRuntime.kt').read_text();methods=set(re.findall(r'external fun (\w+)\(',source))
  cpp=R/'host-app/src/main/cpp'
  native='\n'.join((cpp/name).read_text() for name in ['vm_boot.c','vm_display.c','vm_boot_unpack.c','vm_atomic_publish.c'])
  exported=set(re.findall(r'Java_keal_vm_GuestRuntime_(\w+)\(',native));self.assertEqual(methods,exported)
  self.assertIn('Java_keal_vm_guest_KealBootstrap_nativePrivateBinderStatus',(cpp/'guest_boot_shim.c').read_text())
  self.assertIn('add_library(keal_vm SHARED',(cpp/'CMakeLists.txt').read_text())
  build=(R/'scripts/build_manual.sh').read_text();self.assertIn('scripts/miuix_build.py',build);self.assertIn('libkeal_vm.so',build);self.assertIn('Keal-VM-signed.apk',build)
 def test_rust_core_retained_and_hello_sample_removed(self):
  rust=R/'host-app/src/main/rust'
  self.assertEqual({p.name for p in rust.glob('*.rs')},{'atomic_publish.rs','boot_unpack.rs','bounded_paths.rs','display_bounds.rs','display_copy.rs','installd_owner.rs','native_core.rs'})
  host=R/'host-app/src/main/java/keal/vm'
  self.assertFalse((host/'RustHelloWorldRunner.kt').exists())
  display=(R/'host-app/src/main/cpp/vm_display.c').read_text()
  self.assertIn('eglSwapBuffers(d,w)',display)
  self.assertIn('gles_posts++',display)
  self.assertIn('HOST_GLES_WINDOW_SWAP',display)
 def test_renamed_prefixes_use_derived_lengths(self):
  cpp=R/'host-app/src/main/cpp'
  self.assertIn('strncmp(items[i],"KEAL_VM_BOOT_ROLE=",sizeof("KEAL_VM_BOOT_ROLE=")-1)',(cpp/'vm_boot.c').read_text())
  self.assertIn('strncmp(entry->d_name,".keal_vm-properties-",sizeof(".keal_vm-properties-")-1)',(cpp/'guest_property_service.c').read_text())
 def test_application_package_and_runtime_contract(self):
  host=R/'host-app/src/main/java/keal/vm'
  for p in host.glob('*.kt'):
   self.assertEqual(re.search(r'^package (\S+)',p.read_text())[1],'keal.vm')
  required=(host/'BootInstaller.kt').read_text()
  for name in ['keal_vm-bootclasspath.list','keal_vm-systemserverclasspath.list','keal_vm-boot-libraries.list','keal_vm-properties.files','keal_vm-boot-overrides.prop']:
   self.assertIn(name,required)
if __name__=='__main__':unittest.main(verbosity=2)
