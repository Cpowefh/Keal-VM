package keal.vm

import java.io.*
import java.nio.file.*
import java.nio.file.LinkOption.NOFOLLOW_LINKS
import java.nio.file.StandardCopyOption.*
import java.util.*

class LogStore @Throws(IOException::class) constructor(root: File) {
    private val root=root.canonicalFile
    init { if(Files.isSymbolicLink(root.toPath())) throw IOException("日志根目录不能是符号链接"); if(!this.root.isDirectory && !this.root.mkdirs()) throw IOException("无法创建私有日志目录") }
    fun root(): File = root
    @Throws(IOException::class) fun create(build: String,pid: Int,now: Long): File {
        val run=File(root,"run-$now-${UUID.randomUUID().toString().take(8)}"); if(!run.mkdir()) throw IOException("无法创建本次运行目录")
        val p=Properties().apply { setProperty("run.id",run.name); setProperty("build",build); setProperty("host.pid",pid.toString()); setProperty("started.epoch.ms",now.toString()); setProperty("state","PREPARING"); setProperty("full.Android.boot.verified","false") }; save(run,p); return run
    }
    @Throws(IOException::class) fun metadata(run: File): Properties { check(run); return Properties().apply { FileInputStream(File(run,"run.properties")).use { load(it) } } }
    @Throws(IOException::class) fun state(run: File,state: String,now: Long) { val p=metadata(run); p.setProperty("state",state); p.setProperty("updated.epoch.ms",now.toString()); save(run,p) }
    @Throws(IOException::class) fun writeReport(run: File,text: String) {
        if(text.isBlank()) throw IOException("拒绝保存空启动报告")
        saveFile(run,"boot_report.txt") { it.write(text.toByteArray(Charsets.UTF_8)) }
    }
    private fun save(run: File,p: Properties) = saveFile(run,"run.properties") { p.store(it,"Keal-Vm current run only") }
    private fun saveFile(run: File,name: String,write: (FileOutputStream)->Unit) {
        check(run); val target=File(run,name)
        if(Files.isSymbolicLink(target.toPath())) throw IOException("拒绝覆盖符号链接日志：$name")
        // FileOutputStream avoids an interruptible FileChannel. Only publish
        // after all bytes are written; a failed write leaves the old report.
        val thread=Thread.currentThread(); val wasInterrupted=Thread.interrupted()
        try {
            val temp=File.createTempFile("$name-",".tmp",run)
            try {
                FileOutputStream(temp).use { write(it); it.fd.sync() }
                try { Files.move(temp.toPath(),target.toPath(),ATOMIC_MOVE,REPLACE_EXISTING) }
                catch(_: AtomicMoveNotSupportedException) { Files.move(temp.toPath(),target.toPath(),REPLACE_EXISTING) }
            } finally { temp.delete() }
        } finally { if(wasInterrupted) thread.interrupt() }
    }
    @Throws(IOException::class) fun append(run: File,message: String) {
        check(run); val log=File(run,DiagnosticBundle.SESSION_FILE); if(Files.isSymbolicLink(log.toPath())) throw IOException("日志文件不能是符号链接")
        FileOutputStream(log,true).use { it.write((message+"\n").toByteArray(Charsets.UTF_8)) }
    }
    private fun check(run: File?) { if(run==null || Files.isSymbolicLink(run.toPath()) || run.canonicalFile.parentFile!=root || !run.name.matches(Regex("run-[0-9]{13}-[0-9a-f]{8}"))) throw IOException("拒绝越界运行目录") }
    private fun runs(): List<File> = (root.listFiles() ?: throw IOException("无法读取日志目录")).filter { it.name.matches(Regex("run-[0-9]{13}-[0-9a-f]{8}")) && !Files.isSymbolicLink(it.toPath()) && it.isDirectory }.sortedByDescending { it.name }
    @Throws(IOException::class) fun latest(): File? = runs().firstOrNull()
    @Throws(IOException::class) fun markInterrupted(): Int {
        var count=0; for(run in runs()) { if(!File(run,"run.properties").isFile) continue
            if(metadata(run).getProperty("state","") in arrayOf("PREPARING","RUNNING","STOPPING")) { state(run,"INTERRUPTED_APP_PROCESS_RESTART",System.currentTimeMillis()); append(run,"上次 App 进程已结束；不把中断记为成功。"); count++ }
        }; return count
    }
    @Throws(IOException::class) fun prune(protectedRun: File?,now: Long): Int {
        var kept=0; var deleted=0; var bytes=0L
        val active=protectedRun?.also { check(it) }?.canonicalFile
        if(active?.isDirectory==true) { kept=1; bytes=size(active) }
        for(run in runs()) {
            if(active==run.canonicalFile) continue
            check(run); val amount=size(run); val started=run.name.substring(4,17).toLong()
            if(kept>=KEEP_RUNS || now-started>KEEP_MS || amount>KEEP_BYTES-minOf(bytes,KEEP_BYTES)) { remove(run); deleted++ }
            else { kept++; bytes=minOf(Long.MAX_VALUE-amount,bytes)+amount }
        }; return deleted
    }
    companion object {
        const val KEEP_RUNS=3; const val KEEP_MS=7L*24*60*60*1000; const val KEEP_BYTES=50L*1024*1024
        private fun size(file: File): Long {
            if(Files.isSymbolicLink(file.toPath())) return 0
            if(file.isFile) return file.length()
            var bytes=0L; (file.listFiles() ?: throw IOException("无法统计日志大小")).forEach { bytes=Math.addExact(bytes,size(it)) }; return bytes
        }
        private fun remove(file: File) {
            if(!Files.isSymbolicLink(file.toPath()) && file.isDirectory) (file.listFiles() ?: throw IOException("无法清理日志目录")).forEach(::remove)
            if(!file.delete()) throw IOException("无法删除历史日志: ${file.name}")
        }
        @JvmStatic @Throws(IOException::class) fun pruneLegacy(cache: File): Int {
            var count=0; for(relative in arrayOf("","framework-test","clock-test","boot-test")) {
                val directory=if(relative.isEmpty()) cache else File(cache,relative); if(Files.isSymbolicLink(directory.toPath())) continue
                val names=(DiagnosticBundle.ART_FILES+DiagnosticBundle.CLOCK_META_FILES+DiagnosticBundle.BOOT_FILES+DiagnosticBundle.SESSION_FILE).toSet()
                for(name in names) { val file=File(directory,name); if(Files.exists(file.toPath(),NOFOLLOW_LINKS) && !file.isDirectory) { if(!file.delete()) throw IOException("无法清理旧版日志: $name"); count++ } }
            }; return count
        }
    }
}
