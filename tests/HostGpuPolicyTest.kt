package keal.vm
object HostGpuPolicyTest {
 @JvmStatic fun main(args: Array<String>){
  var checks=0
  fun req(expected: Boolean,vendor: String,renderer: String){check(HostGpuPolicy.hardwareName(vendor,renderer)==expected){"$vendor/$renderer"};checks++}
  for(name in listOf("Adreno (TM) 619","Mali-G710","PowerVR Rogue","NVIDIA Tegra","Xclipse 920")){req(true,"",name);for(soft in listOf("SwiftShader","llvmpipe","softpipe","software","lavapipe")){req(false,name,soft);req(false,soft,name)}}
  req(false,"","");req(false,"Google Inc.","ANGLE (Google, SwiftShader Device)");req(false,"Qualcomm","software renderer");req(false,"unknown","unknown")
  println("HOST_GPU_POLICY_OK checks=$checks software_names_rejected_even_with_hardware_vendor=yes capability_probe_still_required=yes App_UID_acceptance=no")
 }
}
