package keal.vm

import android.content.Context
import android.view.Surface

/** JNI names and instance ownership are retained across the Kotlin migration. */
class GuestRuntime(@Suppress("UNUSED_PARAMETER") context: Context) {
    external fun nativeBootAttempt(rootfs: String, logDirectory: String, nativeLibDir: String): String
    external fun nativeResetBootCancellation()
    external fun nativeStopBootAttempt()
    external fun nativeUnpackBootArchive(archive: String, destination: String): Int
    external fun nativePublishNoReplace(source: String, destination: String): Int
    external fun nativeSetDisplaySurface(surface: Surface?)
    external fun nativeSwapGuestFrame(sequence: Long, generation: Long): Int
    external fun nativeDisplayStats(): String
    external fun nativeCopyDisplayFrameDirect(output: java.nio.ByteBuffer?,metadata: LongArray,knownSequence: Long,knownGeneration: Long): Int
    external fun nativeCopyDisplayFrame(output: ByteArray,metadata: LongArray): Int
}
