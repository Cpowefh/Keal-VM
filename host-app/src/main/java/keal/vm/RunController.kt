package keal.vm

import android.content.Context
import android.os.*
import android.view.Surface
import java.io.*
import java.lang.ref.WeakReference
import java.nio.file.Files

/** Process-wide owner; rotation reattaches a Surface, never launches another guest. */
class RunController private constructor(private val app: Context) {
    fun interface Listener { fun changed(snapshot: Snapshot) }
    data class Snapshot(val status: String,val log: String,val start: Boolean,val stop: Boolean,val export: Boolean)
    private val ui=Handler(Looper.getMainLooper())
    private val display=StringBuilder()
    private var listener=WeakReference<Listener>(null)
    private var store: LogStore?=null
    @Volatile private var runtime: GuestRuntime?=null
    private var surface: Surface?=null
    private var current: File?=null
    private var worker: Thread?=null
    private var initialized=false
    private var exporting=false
    private var stopping=false
    private var automaticStartRequested=false
    private var automaticStartPending=false
    private var status="正在初始化"
    init {
        Thread({
            try {
                val logs=LogStore(File(app.filesDir,"diagnostics")); synchronized(this) { store=logs }
                val interrupted=try { logs.markInterrupted() } catch(e: IOException) { log("历史中断标记未完成：${e.message}"); 0 }
                val old=try { LogStore.pruneLegacy(app.cacheDir) } catch(e: IOException) { log("旧版日志清理未完成，不阻断启动：${e.message}"); 0 }
                try { logs.prune(null,System.currentTimeMillis()) } catch(e: IOException) { log("历史日志清理未完成：${e.message}") }
                System.loadLibrary("keal_vm")
                synchronized(this) { runtime=GuestRuntime(app); runtime!!.nativeSetDisplaySurface(surface?.takeIf { it.isValid }); initialized=true; status="就绪 · 桌面尚未验证" }
                log("启动器 $BUILD；Kotlin 宿主。清理旧版日志 $old 项，中断记录 $interrupted 项。")
                synchronized(this) { if(automaticStartPending) { automaticStartPending=false; start() } }
            } catch(error: Throwable) {
                synchronized(this) { status="初始化失败" }
                try { store?.let { logs -> current=logs.create(BUILD,Process.myPid(),System.currentTimeMillis()); logs.state(current!!,"INIT_FAILED",System.currentTimeMillis()) } } catch(_: IOException) { }
                log(stack(error))
            }
            notifyUi()
        },"keal_vm-initialize").start()
    }
    @Synchronized fun attach(value: Listener) { listener=WeakReference(value); notifyUi() }
    @Synchronized fun detach(value: Listener) { if(listener.get()===value) listener.clear() }
    @Synchronized fun attachSurface(value: Surface) { surface=value; runtime?.nativeSetDisplaySurface(value.takeIf { it.isValid }) }
    @Synchronized fun detachSurface(value: Surface) { if(surface===value) { surface=null; runtime?.nativeSetDisplaySurface(null) } }
    @Synchronized fun displayStats(): String = runtime?.nativeDisplayStats() ?: "显示端尚未初始化；未验证桌面"
    fun copyGraphicsFrame(output: ByteArray,metadata: LongArray): Int = runtime?.nativeCopyDisplayFrame(output,metadata) ?: -1
    fun copyGraphicsFrameDirect(output: java.nio.ByteBuffer?,metadata: LongArray,sequence: Long,generation: Long): Int = runtime?.nativeCopyDisplayFrameDirect(output,metadata,sequence,generation) ?: 0
    @Synchronized fun graphicsEvent(message: String) { log(message) }
    @Synchronized private fun snapshot()=Snapshot(status,display.toString(),initialized && worker==null && !exporting,worker!=null && !stopping,current!=null && worker==null && !exporting)
    private fun notifyUi() { ui.post { val value: Listener?; val s: Snapshot; synchronized(this) { value=listener.get(); s=snapshot() }; value?.changed(s) } }
    @Synchronized private fun log(message: String) {
        display.append(message).append('\n'); if(display.length>180000) display.delete(0,display.length-140000)
        val run=current; val logs=store
        if(logs!=null && run!=null) try { logs.append(run,message) } catch(error: IOException) { display.append("[会话写入失败，原生文件仍独立保留] ${error.message}\n") }
        notifyUi()
    }
    @Synchronized fun startAutomaticallyOnce() {
        if(automaticStartRequested) return
        automaticStartRequested=true; if(!initialized) { automaticStartPending=true; return }; start()
    }
    @Synchronized fun start() {
        if(!initialized || worker!=null || exporting) return
        display.setLength(0); current=null; stopping=false; status="校验并准备客体资源（首次启动可能较慢）"
        runtime!!.nativeResetBootCancellation(); worker=Thread(::run,"keal_vm-start").also { it.start() }; notifyUi()
    }
    private fun run() {
        var run: File?=null
        try {
            val logs=store!!; val rt=runtime!!
            run=logs.create(BUILD,Process.myPid(),System.currentTimeMillis()); synchronized(this) { current=run }
            log("本次运行：${run.name}\n构建：$BUILD\n只有客体真实帧进入宿主 Surface 后才记录显示；画面不等于桌面或启动完成。")
            log("HOST_GRAPHICS_SETTING mode=${GraphicsSettings.selected(app)} guest_GPU_passthrough=no")
            GraphicsSettings.capability?.let { log(it.report()) }
            try { logs.prune(run,System.currentTimeMillis()) } catch(e: IOException) { log("历史日志清理未完成：${e.message}") }
            val assets=BootInstaller.Assets { app.assets.open(it) }; val extractor=BootInstaller.Extractor(rt::nativeUnpackBootArchive); val publisher=ApexInstaller.Publisher(rt::nativePublishNoReplace)
            var root=BootInstaller.install(File(app.filesDir,"guest"),app.cacheDir,assets,extractor)
            root=ApexInstaller.install(root,app.cacheDir,assets,extractor,publisher)
            root=GraphicsInstaller.install(root,app.cacheDir,assets,extractor,publisher)
            root=GuestAppsInstaller.install(root,app.cacheDir,assets,extractor,publisher)
            if(Thread.currentThread().isInterrupted) throw InterruptedIOException("已取消资源准备")
            synchronized(this) { status="启动真实 composer / SurfaceFlinger / framework；等待客体帧" }; notifyUi(); logs.state(run,"RUNNING",System.currentTimeMillis())
            val result=HostBatteryBridge(app,run).start().use {
                log("电池来源：宿主 Android 电池 API，只读转交客体原版 Health HAL；不支持的字段不补值，不提供宿主电源控制。")
                rt.nativeBootAttempt(root.canonicalPath,run.canonicalPath,app.applicationInfo.nativeLibraryDir)
            }
            Files.write(File(run,"boot_report.txt").toPath(),result.toByteArray(Charsets.UTF_8))
            var verdict="运行已结束，系统就绪未验证"
            for(line in result.lineSequence()) if(line.startsWith("==> BOOT_ATTEMPT ")) verdict=line.substring(4)
            val cancelled=synchronized(this) { status=if(stopping) "已停止（未标记系统启动成功）" else verdict; stopping }
            logs.state(run,if(cancelled) "CANCELLED" else verdict,System.currentTimeMillis()); log(result)
        } catch(error: Throwable) {
            synchronized(this) { status=if(stopping || error is InterruptedIOException) "已取消" else "启动失败" }
            var result="BOOT_ATTEMPT_ERROR\n${stack(error)}\nfull_Android_boot_verified=false\n"
            if(run!=null) try { Files.write(File(run,"boot_report.txt").toPath(),result.toByteArray(Charsets.UTF_8)); store!!.state(run,if(stopping) "CANCELLED" else "ERROR",System.currentTimeMillis()) } catch(save: IOException) { result+="\n报告保存失败：$save" }
            log(result)
        } finally { synchronized(this) { worker=null; stopping=false; export(true) }; notifyUi() }
    }
    @Synchronized fun stop() {
        val active=worker ?: return; if(stopping) return
        stopping=true; status="正在停止本次运行"; active.interrupt(); runtime?.nativeStopBootAttempt(); log("停止请求已发送；不会把取消记为成功。"); notifyUi()
    }
    fun export(automatic: Boolean) {
        val run: File
        synchronized(this) { if(worker!=null || exporting) return; run=current ?: return; exporting=true }
        log(if(automatic) "正在自动导出本次日志…" else "正在导出本次日志…"); notifyUi()
        Thread({
            try { val destination=LogExporter.export(app,run,"App build: $BUILD\nRun: ${run.name}\nExport time: ${java.util.Date()}\nHost SDK: ${Build.VERSION.SDK_INT}"); log("Keal-VM 历史日志已清理，本次完整日志已保存：$destination") }
            catch(error: Throwable) { log("导出失败，未宣称保存成功：${stack(error)}\n原始文件仍在：$run") }
            finally { try { store!!.prune(run,System.currentTimeMillis()) } catch(e: IOException) { log("历史记录清理未完成：${e.message}") }; synchronized(this) { exporting=false }; notifyUi() }
        },"keal_vm-export-current-run").start()
    }
    companion object {
        const val BUILD="20261213-keal-vm-release-v53"
        private var instance: RunController?=null
        @JvmStatic @Synchronized fun get(context: Context): RunController = instance ?: RunController(context.applicationContext).also { instance=it }
        private fun stack(error: Throwable)=StringWriter().also { error.printStackTrace(PrintWriter(it)) }.toString()
    }
}
