package keal.vm

/** Conservative renderer-name screening, not proof of guest driver isolation. */
object HostGpuPolicy {
    fun hardwareName(vendor: String,renderer: String): Boolean {
        val text="$vendor $renderer".lowercase(java.util.Locale.ROOT)
        return text.isNotBlank() && listOf("swiftshader","llvmpipe","softpipe","software","lavapipe").none { text.contains(it) } && listOf("adreno","mali","powervr","tegra","vivante","videocore","xclipse","apple gpu","intel","nvidia","amd","qualcomm","arm").any { text.contains(it) }
    }
}
