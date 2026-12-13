package keal.vm

import android.system.Os
import android.system.OsConstants
import android.system.ErrnoException
import org.json.*
import java.io.*
import java.nio.file.*
import java.nio.file.StandardCopyOption.*
import java.nio.file.LinkOption.NOFOLLOW_LINKS
import java.security.MessageDigest
import java.util.*

/** Verified additive factory archive, never privileged apexd or user data replacement. */
object ApexInstaller {
    private fun catalogPath(hash: String): String {
        if(!hash.matches(Regex("[0-9a-f]{64}"))) throw IOException("APEX_INVALID_CATALOG_ID")
        return "system/etc/keal_vm-apex/catalog-$hash.json"
    }
    private const val RECEIPT=".keal_vm-apex-ready"
    private const val VERSION="20261203-apex-v1"
    fun interface Publisher { fun publish(source: String,target: String): Int }
    private fun cancelled() { if(Thread.currentThread().isInterrupted) throw InterruptedIOException("APEX_INSTALL_CANCELLED") }
    private fun digest(file: File): String {
        val hash=MessageDigest.getInstance("SHA-256")
        FileInputStream(file).use { input -> val buffer=ByteArray(65536)
            while(true) { val n=input.read(buffer); if(n<0) break; cancelled(); hash.update(buffer,0,n) }
        }
        return hash.digest().joinToString("") { String.format(Locale.ROOT,"%02x",it.toInt() and 255) }
    }
    private fun member(root: File,relative: String): File {
        if(relative.isEmpty() || relative.startsWith("/") || '\\' in relative || '\u0000' in relative) throw IOException("Unsafe APEX path")
        var at=root; for(part in relative.split('/')) {
            if(part.isEmpty() || part=="." || part=="..") throw IOException("Unsafe APEX path component")
            at=File(at,part); if(Files.isSymbolicLink(at.toPath())) throw IOException("Symlink in private APEX path")
        }
        if(!at.canonicalPath.startsWith(root.canonicalPath+File.separator)) throw IOException("APEX path escaped root")
        return at
    }
    private fun allowed(p: String) = arrayOf("apex/","system/apex/","system/system_ext/apex/","system/product/apex/","vendor/apex/","odm/apex/").any(p::startsWith) || p.matches(Regex("system/framework/keal_vm-bootstrap-[0-9a-f]{64}\\.jar"))
    private fun remove(file: File) {
        if(!Files.exists(file.toPath(),NOFOLLOW_LINKS)) return
        if(!Files.isSymbolicLink(file.toPath()) && file.isDirectory) (file.listFiles() ?: throw IOException("Cannot list private APEX staging")).forEach(::remove)
        Files.delete(file.toPath())
    }
    private fun catalog(root: File,expected: String): JSONObject {
        val f=member(root,catalogPath(expected)); if(!f.isFile || f.length() !in 1..4194304L || digest(f)!=expected) throw IOException("APEX_CATALOG_HASH_MISMATCH")
        val c=JSONObject(f.readText(Charsets.UTF_8)); if(c.getInt("schema")!=1 || c.getString("version")!=VERSION) throw IOException("APEX_CATALOG_SCHEMA_UNSUPPORTED")
        if(c.getJSONArray("modules").length() !in 1..128 || c.getJSONArray("files").length() !in 1..65536) throw IOException("APEX_CATALOG_BOUNDS")
        return c
    }
    private fun ready(root: File,expected: String): Boolean {
        cancelled()
        try {
            val receipt=member(root,RECEIPT); if(!receipt.isFile || receipt.length()>256 || receipt.readText(Charsets.UTF_8).trim().split("\n").firstOrNull()!=expected) return false
            val c=catalog(root,expected); val bootHash=c.getString("bootstrapSha256")
            if(!bootHash.matches(Regex("[0-9a-f]{64}")) || c.getString("bootstrapPath")!="system/framework/keal_vm-bootstrap-$bootHash.jar" || receipt.readText(Charsets.US_ASCII)!="$expected\n$bootHash\n") return false
            val files=c.getJSONArray("files")
            for(i in 0 until files.length()) { cancelled(); val item=files.getJSONObject(i); val p=item.getString("path"); if(!allowed(p)) return false
                val f=member(root,p); if(!f.isFile || f.length()!=item.getLong("bytes") || digest(f)!=item.getString("sha256")) return false
            }
            val modules=c.getJSONArray("modules")
            for(i in 0 until modules.length()) { val m=modules.getJSONObject(i)
                if(m.getBoolean("isActive")) {
                    if(m.isNull("manifestPath") || m.isNull("treePath")) return false
                    if(digest(member(root,m.getString("manifestPath")))!=m.getString("manifestSha256") || !member(root,m.getString("treePath")).isDirectory) return false
                } else if(!m.isNull("manifestPath") || !m.isNull("treePath")) return false
                if(digest(member(root,m.getString("containerPath")))!=m.getString("containerSha256")) return false
            }; return true
        } catch(e: InterruptedIOException) { throw e } catch(_: IOException) { return false } catch(_: JSONException) { return false }
    }
    private fun syncDirectory(directory: File) {
        var fd: FileDescriptor?=null; var primary: IOException?=null
        try { fd=Os.open(directory.path,OsConstants.O_RDONLY or OsConstants.O_CLOEXEC,0)
            if(!OsConstants.S_ISDIR(Os.fstat(fd).st_mode)) throw IOException("APEX sync target is not a directory")
            Os.fsync(fd)
        } catch(e: ErrnoException) { val error=IOException("Cannot persist APEX directory",e); primary=error; throw error }
        catch(e: IOException) { primary=e; throw e }
        finally { fd?.let { try { Os.close(it) } catch(e: ErrnoException) { val cleanup=IOException("Cannot close APEX directory",e); if(primary!=null) primary.addSuppressed(cleanup) else throw cleanup } } }
    }
    private fun place(stage: File,root: File,relative: String,bytes: Long,expected: String,dirty: MutableSet<File>,publisher: Publisher) {
        if(!expected.matches(Regex("[0-9a-f]{64}")) || bytes<0) throw IOException("Bad APEX file record")
        val target=member(root,relative)
        fun matching(f: File) = f.isFile && f.length()==bytes && digest(f)==expected
        if(Files.exists(target.toPath(),NOFOLLOW_LINKS)) { if(!matching(target)) throw IOException("APEX_EXISTING_FILE_MISMATCH: $relative"); return }
        val source=member(stage,relative); if(!matching(source)) throw IOException("APEX_SUPPLEMENT_FILE_MISMATCH: $relative")
        val parent=target.parentFile!!; if(!parent.isDirectory && !parent.mkdirs()) throw IOException("Cannot create APEX destination"); member(root,relative)
        val error=publisher.publish(source.path,target.path)
        if(error==OsConstants.EEXIST) { if(!matching(target)) throw IOException("APEX_PUBLISH_NOREPLACE_RACE_MISMATCH: $relative") }
        else if(error!=0) throw IOException("APEX_PUBLISH_NOREPLACE_FAILED: $relative errno=$error")
        FileInputStream(target).use { it.fd.sync() }
        var directory: File?=target.parentFile
        while(directory!=null && directory.canonicalPath.startsWith(root.canonicalPath)) { dirty.add(directory); if(directory==root) break; directory=directory.parentFile }
    }
    @JvmStatic @Synchronized @Throws(IOException::class)
    fun install(rootArg: File,cache: File,assets: BootInstaller.Assets,extractor: BootInstaller.Extractor,publisher: Publisher): File {
        cancelled(); val root=rootArg.canonicalFile
        if(Files.isSymbolicLink(rootArg.toPath()) || !root.isDirectory) throw IOException("Invalid private boot root")
        val m=Properties().apply { assets.open("apex-runtime.properties").use { load(it) } }
        val base=Properties().apply { assets.open("boot-runtime.properties").use { load(it) } }
        val expected=m.getProperty("archive.sha256",""); val catalogHash=m.getProperty("catalog.sha256",""); val bootHash=m.getProperty("bootstrap.sha256","")
        if(m.getProperty("version")!=VERSION || !expected.matches(Regex("[0-9a-f]{64}")) || !catalogHash.matches(Regex("[0-9a-f]{64}")) || !bootHash.matches(Regex("[0-9a-f]{64}")) || base.getProperty("archive.sha256","")!=m.getProperty("base.archive.sha256")) throw IOException("APEX_INSTALL_INVALID_METADATA")
        val stage=File(root.parentFile,".apex-staging-v1"); val archive=File(cache,"apex-supplement.tar.gz")
        if(ready(root,catalogHash)) { remove(stage); remove(archive); return root }
        remove(stage); remove(archive)
        val compressed: Long; val unpacked: Long
        try { compressed=m.getProperty("archive.bytes").toLong(); unpacked=m.getProperty("unpacked.bytes").toLong() } catch(e: RuntimeException) { throw IOException("Invalid APEX size metadata",e) }
        if(compressed !in 1..1073741824L || unpacked !in 1..4294967296L || root.usableSpace<compressed+unpacked+67108864L) throw IOException("APEX_INSTALL_SIZE_OR_SPACE")
        if(!stage.mkdir()) throw IOException("Cannot create private APEX staging")
        var primary: Throwable?=null
        try {
            assets.open("apex-supplement.tar.gz").use { input -> FileOutputStream(archive).use { output ->
                val b=ByteArray(65536); var size=0L
                while(true) { val n=input.read(b); if(n<0) break; cancelled(); size+=n; if(size>compressed) throw IOException("APEX archive too large"); output.write(b,0,n) }
                output.fd.sync(); if(size!=compressed) throw IOException("Truncated APEX archive")
            } }
            if(digest(archive)!=expected) throw IOException("APEX_INSTALL_ARCHIVE_HASH_MISMATCH")
            if(extractor.unpack(archive.path,stage.path)<=0) throw IOException("APEX_INSTALL_UNPACK_FAILED"); cancelled()
            val c=catalog(stage,catalogHash); if(c.getString("bootstrapSha256")!=bootHash || c.getString("bootstrapPath")!="system/framework/keal_vm-bootstrap-$bootHash.jar") throw IOException("APEX_BOOTSTRAP_METADATA_MISMATCH")
            val files=c.getJSONArray("files"); val dirty=HashSet<File>()
            for(i in 0 until files.length()) { cancelled(); val item=files.getJSONObject(i); val p=item.getString("path"); if(!allowed(p)) throw IOException("Unsupported APEX target"); place(stage,root,p,item.getLong("bytes"),item.getString("sha256"),dirty,publisher) }
            val currentCatalog=catalogPath(catalogHash); val source=member(stage,currentCatalog); place(stage,root,currentCatalog,source.length(),catalogHash,dirty,publisher)
            dirty.sortedByDescending { it.path.length }.forEach { cancelled(); syncDirectory(it) }
            val temporary=File(root,".keal_vm-apex-ready.tmp"); if(Files.isSymbolicLink(temporary.toPath())) throw IOException("Unsafe APEX receipt")
            FileOutputStream(temporary).use { it.write((catalogHash+"\n"+bootHash+"\n").toByteArray(Charsets.US_ASCII)); it.fd.sync() }
            Files.move(temporary.toPath(),member(root,RECEIPT).toPath(),REPLACE_EXISTING,ATOMIC_MOVE); syncDirectory(root)
            if(!ready(root,catalogHash)) throw IOException("APEX_INSTALL_INCOMPLETE"); return root
        } catch(e: JSONException) { primary=e; throw IOException("Invalid APEX catalog",e) }
        catch(e: Throwable) { primary=e; throw e }
        finally {
            var cleanup: IOException?=null
            for(f in arrayOf(archive,stage)) try { remove(f) } catch(e: IOException) { if(cleanup==null) cleanup=e else cleanup.addSuppressed(e) }
            cleanup?.let { if(primary!=null) primary.addSuppressed(it) else throw it }
        }
    }
}
