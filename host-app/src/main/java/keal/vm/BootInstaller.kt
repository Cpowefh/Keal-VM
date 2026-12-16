package keal.vm

import java.io.*
import java.nio.file.Files
import java.nio.file.LinkOption.NOFOLLOW_LINKS
import java.security.MessageDigest
import java.util.Properties

/** Same pinned archive, cancellation, no-symlink checks and rollback as the Java installer. */
object BootInstaller {
    fun interface Assets { @Throws(IOException::class) fun open(name: String): InputStream }
    fun interface Extractor { fun unpack(archive: String, destination: String): Int }
    private val required = arrayOf("system/lib64/libandroid_runtime.so", "apex/com.android.art/lib64/libart.so", "system/framework/framework.jar", "system/framework/services.jar", "system/etc/keal_vm-bootclasspath.list", "system/etc/keal_vm-systemserverclasspath.list", "system/etc/keal_vm-boot-libraries.list", "system/etc/keal_vm-properties.files", "system/etc/keal_vm-boot-overrides.prop")
    private fun cancelled() { if (Thread.currentThread().isInterrupted) throw InterruptedIOException("BOOT_INSTALL_CANCELLED") }
    private fun ready(root: File, version: String): Boolean = try {
        !Files.isSymbolicLink(root.toPath()) && !Files.isSymbolicLink(File(root,"boot-runtime-version.txt").toPath()) &&
            File(root,"boot-runtime-version.txt").readText().trim() == version && required.all {
                val file = File(root,it); !Files.isSymbolicLink(file.toPath()) && file.isFile && file.length() > 0
            }
    } catch (_: IOException) { false }
    // Init normally creates /data/anr. Also repair existing private installations
    // without replacing guest state or following a symlink into another tree.
    private fun prepareRuntimeDirs(root: File) {
        for (relative in arrayOf("data/anr", "data/system/environ", "data/dalvik-cache",
                "data/resource-cache", "data/local/tmp", "data/misc", "dev/socket")) {
            var path = root.toPath()
            for (part in relative.split('/')) {
                path = path.resolve(part)
                if (!Files.exists(path, NOFOLLOW_LINKS)) Files.createDirectory(path)
                if (!Files.isDirectory(path, NOFOLLOW_LINKS)) throw IOException("Invalid runtime directory: $relative")
            }
        }
    }
    private fun remove(file: File) {
        if (!Files.exists(file.toPath(), NOFOLLOW_LINKS)) return
        if (!Files.isSymbolicLink(file.toPath()) && file.isDirectory) {
            (file.listFiles() ?: throw IOException("Cannot list private boot directory")).forEach(::remove)
        }
        if (!file.delete()) throw IOException("Cannot remove private boot staging entry: ${file.name}")
    }
    @JvmStatic @Synchronized @Throws(IOException::class)
    fun install(guestParent: File, cache: File, assets: Assets, extractor: Extractor): File {
        cancelled()
        val metadata = Properties().apply { assets.open("boot-runtime.properties").use { load(it) } }
        val version = metadata.getProperty("version", "")
        val expected = metadata.getProperty("archive.sha256", "")
        if (version != "20261213-keal-vm-boot-v1" || !expected.matches(Regex("[0-9a-f]{64}"))) throw IOException("BOOT_INSTALL_INVALID_METADATA")
        val parent = guestParent.canonicalFile
        if (!parent.isDirectory && !parent.mkdirs()) throw IOException("Cannot create private guest parent")
        val root = File(parent,"boot-root"); val staging = File(parent,".boot-staging-v9"); val previous = File(parent,".boot-previous-v9"); val archive = File(cache,"boot-rootfs.tar.gz")
        if (!Files.exists(root.toPath(),NOFOLLOW_LINKS) && ready(previous,version) && !previous.renameTo(root)) throw IOException("Cannot recover previous verified boot runtime")
        cancelled()
        if (ready(root,version)) { prepareRuntimeDirs(root); remove(staging); remove(previous); remove(archive); return root }
        remove(staging); remove(archive)
        val unpacked: Long; val compressed: Long
        try { unpacked=metadata.getProperty("unpacked.bytes").toLong(); compressed=metadata.getProperty("archive.bytes").toLong() }
        catch (error: RuntimeException) { throw IOException("Invalid boot asset size metadata",error) }
        if (unpacked !in 1..4294967296L || compressed !in 1..1073741824L) throw IOException("Invalid boot asset size bounds")
        if (parent.usableSpace < unpacked+compressed+67108864L) throw IOException("BOOT_INSTALL_INSUFFICIENT_SPACE: need archive plus unpacked runtime and 64MiB margin")
        if (!staging.mkdir()) throw IOException("Cannot create empty private boot staging directory")
        var primary: Throwable? = null
        try {
            val digest = MessageDigest.getInstance("SHA-256"); var size=0L
            assets.open("boot-rootfs.tar.gz").use { input -> FileOutputStream(archive).use { output ->
                val buffer=ByteArray(65536)
                while (true) { val count=input.read(buffer); if(count<0) break; cancelled(); size+=count
                    if(size>compressed) throw IOException("Boot archive exceeds declared size")
                    digest.update(buffer,0,count); output.write(buffer,0,count)
                }
            } }
            val actual=digest.digest().joinToString("") { "%02x".format(it.toInt() and 255) }
            if(size!=compressed || actual!=expected) throw IOException("BOOT_INSTALL_ARCHIVE_HASH_MISMATCH")
            cancelled(); val files=extractor.unpack(archive.absolutePath,staging.absolutePath); cancelled()
            if(files<=0) throw IOException("BOOT_INSTALL_STREAMING_UNPACK_FAILED")
            if(!ready(staging,version)) throw IOException("BOOT_INSTALL_REQUIRED_FILES_MISSING")
            prepareRuntimeDirs(staging)
            remove(previous); val saved=root.exists()
            if(saved && !root.renameTo(previous)) throw IOException("Cannot preserve old boot runtime")
            if(!staging.renameTo(root)) {
                if(saved && !previous.renameTo(root)) throw IOException("Boot install rename failed; previous runtime preserved separately")
                throw IOException("Cannot activate new boot runtime")
            }
            remove(previous); return root
        } catch(error: Throwable) { primary=error; throw error }
        finally {
            var cleanup: IOException?=null
            for(file in arrayOf(archive,staging)) try { remove(file) } catch(error: IOException) { if(cleanup==null) cleanup=error else cleanup.addSuppressed(error) }
            cleanup?.let { if(primary!=null) primary.addSuppressed(it) else throw it }
        }
    }
}
