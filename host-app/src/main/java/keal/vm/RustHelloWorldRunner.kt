package keal.vm

import android.content.Context
import java.io.File
import java.io.IOException
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicBoolean

/** Executes the real Rust/Bionic PIE ELF extracted as an app native payload. */
object RustHelloWorldRunner {
    private const val FILE_NAME = "libkeal_vm_helloworld.so"
    private val running = AtomicBoolean(false)

    /** Returns false when another invocation is still running. */
    fun runAsync(context: Context, callback: (String) -> Unit): Boolean {
        if (!running.compareAndSet(false, true)) return false
        val app = context.applicationContext
        try {
            Thread({
                try {
                    val executable = File(app.applicationInfo.nativeLibraryDir, FILE_NAME)
                    if (!executable.isFile || !executable.canExecute()) {
                        throw IOException("APK 中的 Rust ELF 不存在或不可执行：${executable.absolutePath}")
                    }
                    val process = ProcessBuilder(executable.absolutePath)
                        .redirectErrorStream(true)
                        .directory(app.filesDir)
                        .start()
                    val completed = process.waitFor(10, TimeUnit.SECONDS)
                    if (!completed) {
                        process.destroyForcibly()
                        process.waitFor()
                    }
                    val output = process.inputStream.bufferedReader(Charsets.UTF_8).use { it.readText() }
                    val exitCode = if (completed) process.exitValue() else -1
                    val shown = output.trimEnd().ifEmpty { "<无标准输出>" }
                    callback(if (completed) {
                        "Rust Hello World\nexit=$exitCode\n$shown"
                    } else {
                        "Rust Hello World 执行超时，已终止\n$shown"
                    })
                } catch (error: Throwable) {
                    callback("Rust Hello World 执行失败\n${error::class.java.simpleName}: ${error.message}\n${stack(error)}")
                } finally {
                    running.set(false)
                }
            }, "keal_vm-rust-hello-world").start()
        } catch (error: Throwable) {
            running.set(false)
            callback("Rust Hello World 启动失败\n${error::class.java.simpleName}: ${error.message}\n${stack(error)}")
        }
        return true
    }

    private fun stack(error: Throwable): String {
        val writer = java.io.StringWriter()
        java.io.PrintWriter(writer).use { error.printStackTrace(it) }
        return writer.toString()
    }
}
