package keal.vm

import android.content.Context

/** Persist only user choice, never cache a hardware-success verdict on disk. */
object GraphicsSettings {
    const val CPU="cpu-surface"
    const val GLES="host-opengles"
    fun selected(context: Context): String = if(context.getSharedPreferences("graphics",Context.MODE_PRIVATE).getBoolean("host_gles",false)) GLES else CPU
    fun save(context: Context,enabled: Boolean): Boolean = context.getSharedPreferences("graphics",Context.MODE_PRIVATE).edit().putBoolean("host_gles",enabled).commit()
    @Volatile var capability: SystemGpuProbe.Result?=null
    @Volatile var lastFrameProof="尚无系统 GPU 客体帧显示证据"
}
