package keal.vm

import org.json.JSONObject
import java.io.*
import java.nio.file.*
import java.nio.file.LinkOption.NOFOLLOW_LINKS
import java.security.MessageDigest
import java.util.Properties

/** Additive, hash-verified original graphics payload. No guest ELF is patched. */
object GraphicsInstaller {
    private fun cancelled() { if(Thread.currentThread().isInterrupted) throw InterruptedIOException("GRAPHICS_INSTALL_CANCELLED") }
    private fun sha(file: File): String = file.inputStream().use(::sha)
    private fun sha(input: InputStream): String { val h=MessageDigest.getInstance("SHA-256"); val b=ByteArray(65536); while(true) { val n=input.read(b); if(n<0) break; cancelled(); h.update(b,0,n) }; return h.digest().joinToString("") { "%02x".format(it.toInt() and 255) } }
    private fun member(root: File,path: String): File {
        if(path.isEmpty() || path.startsWith('/') || '\\' in path || '\u0000' in path) throw IOException("GRAPHICS_UNSAFE_PATH")
        var at=root; for(part in path.split('/')) { if(part.isEmpty() || part=="." || part=="..") throw IOException("GRAPHICS_UNSAFE_PATH"); at=File(at,part); if(Files.isSymbolicLink(at.toPath())) throw IOException("GRAPHICS_SYMLINK") }
        if(!at.canonicalPath.startsWith(root.canonicalPath+File.separator)) throw IOException("GRAPHICS_PATH_ESCAPE")
        return at
    }
    private fun remove(file: File) { if(!Files.exists(file.toPath(),NOFOLLOW_LINKS)) return; if(!Files.isSymbolicLink(file.toPath()) && file.isDirectory) (file.listFiles() ?: throw IOException("GRAPHICS_CLEANUP_LIST")).forEach(::remove); Files.delete(file.toPath()) }
    @JvmStatic @Synchronized @Throws(IOException::class)
    fun install(rootArg: File,cache: File,assets: BootInstaller.Assets,extractor: BootInstaller.Extractor,publisher: ApexInstaller.Publisher): File {
        cancelled(); if(Files.isSymbolicLink(rootArg.toPath())) throw IOException("GRAPHICS_ROOT_SYMLINK"); val root=rootArg.canonicalFile
        val meta=Properties().apply { assets.open("graphics-runtime.properties").use { load(it) } }
        if(meta.getProperty("version")!="20261206-graphics-v1") throw IOException("GRAPHICS_VERSION")
        val manifestBytes=assets.open("graphics-manifest.json").use { input ->
            val out=ByteArrayOutputStream(); val b=ByteArray(4096)
            while(true) { val n=input.read(b); if(n<0) break; if(out.size()+n>1048576) throw IOException("GRAPHICS_MANIFEST_TOO_LARGE"); out.write(b,0,n) }; out.toByteArray()
        }
        if(sha(ByteArrayInputStream(manifestBytes))!=meta.getProperty("manifest.sha256")) throw IOException("GRAPHICS_MANIFEST_HASH")
        val manifest=JSONObject(String(manifestBytes,Charsets.UTF_8)); if(manifest.getInt("schema")!=1 || manifest.getString("version")!=meta.getProperty("version")) throw IOException("GRAPHICS_MANIFEST_SCHEMA")
        val files=manifest.getJSONArray("files"); if(files.length() !in 1..512 || files.length().toString()!=meta.getProperty("files.count")) throw IOException("GRAPHICS_MANIFEST_COUNT")
        val missing=ArrayList<Int>(); val paths=HashSet<String>()
        fun matches(f: File,item: JSONObject) = f.isFile && f.length()==item.getLong("bytes") && sha(f)==item.getString("sha256")
        for(i in 0 until files.length()) { cancelled(); val item=files.getJSONObject(i); val path=item.getString("path")
            if(!paths.add(path) || !GraphicsPayloadPolicy.permits(path) || item.getLong("bytes") !in 1..268435456L || !item.getString("sha256").matches(Regex("[0-9a-f]{64}"))) throw IOException("GRAPHICS_BAD_RECORD")
            val target=member(root,path)
            if(Files.exists(target.toPath(),NOFOLLOW_LINKS)) { if(!matches(target,item)) throw IOException("GRAPHICS_EXISTING_FILE_MISMATCH: $path") } else missing.add(i)
        }
        val stage=File(root.parentFile,".graphics-staging-v1"); val archive=File(cache,"graphics-supplement.tar.gz")
        remove(stage); remove(archive); if(missing.isEmpty()) return root
        val compressed=meta.getProperty("archive.bytes").toLong(); val unpacked=meta.getProperty("unpacked.bytes").toLong()
        if(compressed !in 1..1073741824L || unpacked !in 1..2147483648L || root.usableSpace<compressed+unpacked+67108864L) throw IOException("GRAPHICS_INSTALL_SIZE_OR_SPACE")
        if(!stage.mkdir()) throw IOException("GRAPHICS_STAGE_CREATE")
        var primary: Throwable?=null
        try {
            assets.open("graphics-supplement.tar.gz").use { input -> FileOutputStream(archive).use { out -> val b=ByteArray(65536); var size=0L
                while(true) { val n=input.read(b); if(n<0) break; cancelled(); size+=n; if(size>compressed) throw IOException("GRAPHICS_ARCHIVE_OVERSIZE"); out.write(b,0,n) }; out.fd.sync(); if(size!=compressed) throw IOException("GRAPHICS_ARCHIVE_TRUNCATED")
            } }
            if(sha(archive)!=meta.getProperty("archive.sha256")) throw IOException("GRAPHICS_ARCHIVE_HASH")
            if(extractor.unpack(archive.path,stage.path)<=0) throw IOException("GRAPHICS_UNPACK_FAILED")
            // Verify every missing entry before publishing the first new inode.
            for(i in missing) { cancelled(); val item=files.getJSONObject(i); if(!matches(member(stage,item.getString("path")),item)) throw IOException("GRAPHICS_STAGED_HASH") }
            for(i in missing) { cancelled(); val item=files.getJSONObject(i); val path=item.getString("path"); val target=member(root,path); val parent=target.parentFile!!
                if(!parent.isDirectory && !parent.mkdirs()) throw IOException("GRAPHICS_DESTINATION_CREATE"); member(root,path)
                val error=publisher.publish(member(stage,path).path,target.path)
                if(error!=0 && error!=android.system.OsConstants.EEXIST) throw IOException("GRAPHICS_NOREPLACE_FAILED: $path errno=$error")
                if(!matches(target,item)) throw IOException("GRAPHICS_PUBLISHED_HASH: $path")
                FileInputStream(target).use { it.fd.sync() }
            }
            return root
        } catch(e: Throwable) { primary=e; throw e }
        finally { var cleanup: IOException?=null; for(f in arrayOf(archive,stage)) try { remove(f) } catch(e: IOException) { if(cleanup==null) cleanup=e else cleanup.addSuppressed(e) }; cleanup?.let { if(primary!=null) primary.addSuppressed(it) else throw it } }
    }
}
