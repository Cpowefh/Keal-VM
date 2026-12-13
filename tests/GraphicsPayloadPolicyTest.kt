package keal.vm
object GraphicsPayloadPolicyTest {
 @JvmStatic fun main(args: Array<String>){
  var checks=0
  fun req(expected: Boolean,path: String){check(GraphicsPayloadPolicy.permits(path)==expected){path};checks++}
  check(args.isNotEmpty());for(path in args)req(true,path)
  for(path in listOf("vendor/bin/hw/android.hardware.health-service.example","vendor/bin/hw/android.hardware.power-service.example","vendor/etc/vintf/manifest/android.hardware.health-service.example.xml","vendor/etc/vintf/manifest/power-default.xml"))req(true,path)
  for(path in listOf("","/system/lib64/libc.so","system/lib64/../x","system/lib64/./x","system/lib64//x","system/lib64/","system/lib64/x\u0000y","system/lib64/x\\y","vendor/bin/hw/other-daemon","vendor/etc/vintf/manifest/other.xml","vendor/bin/hw/android.hardware.power-service.example.evil","vendor/etc/vintf/manifest/power-default.xml.evil","dev/binder","data/user/0/a","sys/power/state","system/lib/libc.so","vendor/etc/passwd"))req(false,path)
  println("GRAPHICS_PAYLOAD_POLICY_OK checks=$checks all_current_manifest_paths=yes exact_Power_HAL_and_manifest=yes traversal_foreign_daemon_data_device_paths_denied=yes")
 }
}
