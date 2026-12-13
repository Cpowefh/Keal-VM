package keal.vm

/** Explicit additive guest-image paths; never admits a host device or data path. */
object GraphicsPayloadPolicy {
    @JvmStatic fun permits(path: String): Boolean {
        if(path.isEmpty()||path.startsWith('/')||'\\' in path||'\u0000' in path||path.split('/').any { it.isEmpty()||it=="."||it==".." })return false
        return path=="vendor/bin/hw/android.hardware.health-service.example" ||
            path=="vendor/bin/hw/android.hardware.power-service.example" ||
            path=="vendor/etc/vintf/manifest/android.hardware.health-service.example.xml" ||
            path=="vendor/etc/vintf/manifest/power-default.xml" ||
            path.startsWith("system/bin/")||path.startsWith("system/lib64/")||
            path.startsWith("vendor/lib64/")||path.startsWith("apex/")
    }
}
