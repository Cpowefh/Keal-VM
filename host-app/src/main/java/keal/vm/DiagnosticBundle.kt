package keal.vm

import java.io.*
import java.nio.file.Files
import java.nio.file.LinkOption.NOFOLLOW_LINKS

/** Streams raw current-session files, never the truncated UI preview. */
object DiagnosticBundle {
    @JvmField val ART_FILES=arrayOf("art_report.txt","art_stdout.log","art_stderr.log","art_linker_list.log","art_linker_list_error.log","art_logcat.log","art_logcat_error.log","art_ld.config.txt","art_public_libraries.log","art_property_manifest.log","art_guest_build.prop")
    @JvmField val CLOCK_META_FILES=arrayOf("clock-native-spec.properties","clock_spec_verification.log")
    @JvmField val BOOT_FILES=arrayOf("boot_report.txt","boot_stdout.log","boot_stderr.log","boot_linker_list.log","boot_linker_list_error.log","boot_ld.config.txt","bootclasspath.list","systemserverclasspath.list","boot_host_process.status","boot_guest_process.status","composer_stdout.log","composer_stderr.log","surfaceflinger_stdout.log","surfaceflinger_stderr.log","display_bridge.log","suspend_control_stdout.log","suspend_control_stderr.log","bootanimation_stdout.log","bootanimation_stderr.log","health_stdout.log","health_stderr.log","installd_stdout.log","installd_stderr.log","power_stdout.log","power_stderr.log","host_battery_status.txt","host_battery_snapshot.txt","host_battery_samples.log")
    const val SESSION_FILE="keal_vm_session.log"
    @JvmStatic @Throws(IOException::class) fun clearArtFiles(cache: File) { clear(cache,ART_FILES+CLOCK_META_FILES) }
    @JvmStatic @Throws(IOException::class) fun clearBootFiles(directory: File) { clear(directory,BOOT_FILES) }
    private fun clear(directory: File,names: Array<String>) { names.forEach { val f=File(directory,it); if(f.exists() && !f.delete()) throw IOException("无法清除上次日志: $it") } }
    @JvmStatic @Throws(IOException::class)
    fun write(out: OutputStream,run: File?,metadata: String) {
        if(run==null || !File(run,"run.properties").isFile) throw IOException("没有可导出的本次运行记录")
        text(out,"Keal-VM current-run diagnostics\nScope: one selected run only; no mixed historical test versions; full raw files are streamed.\n$metadata\n")
        appendFile(out,File(run,"run.properties"),"run.properties"); appendFile(out,File(run,SESSION_FILE),SESSION_FILE)
        for(name in BOOT_FILES+arrayOf("private_binder_stdout.log","private_binder_stderr.log","private_binder_report.txt")) {
            val file=File(run,name); if(Files.exists(file.toPath(),NOFOLLOW_LINKS)) appendFile(out,file,name)
        }
        text(out,"\n===== END OF CURRENT RUN =====\n")
    }
    private fun appendFile(out: OutputStream,file: File,label: String) {
        text(out,"\n===== BEGIN $label =====\n")
        if(Files.isSymbolicLink(file.toPath())) throw IOException("拒绝导出符号链接日志")
        if(!file.isFile) text(out,"[Not generated in the current run / unavailable]\n") else {
            var remaining=file.length(); text(out,"[snapshot_bytes=$remaining]\n[last_modified_epoch_ms=${file.lastModified()}]\n")
            FileInputStream(file).use { input -> val buffer=ByteArray(16384)
                while(remaining>0) { val count=input.read(buffer,0,minOf(buffer.size.toLong(),remaining).toInt()); if(count<0) throw IOException("日志在导出期间被截断: ${file.name}"); out.write(buffer,0,count); remaining-=count }
            }
        }
        text(out,"\n===== END $label =====\n")
    }
    private fun text(out: OutputStream,text: String) { out.write(text.toByteArray(Charsets.UTF_8)) }
}
