package keal.vm

import android.content.*
import android.os.Environment
import android.provider.MediaStore
import java.io.*
import java.text.SimpleDateFormat
import java.util.*

object LogExporter {
    private val directory=Environment.DIRECTORY_DOWNLOADS+"/Keal-VM/"
    @Throws(IOException::class) fun export(context: Context,run: File,metadata: String): String {
        deleteHistoricalLogs(context)
        val stamp=SimpleDateFormat("yyyyMMdd-HHmmss-SSS",Locale.ROOT).format(Date())
        val version=try { context.packageManager.getPackageInfo(context.packageName,0).longVersionCode } catch(e: android.content.pm.PackageManager.NameNotFoundException) { throw IOException("无法读取当前安装版本，拒绝生成无版本日志名",e) }
        val name="$stamp-v$version.log"; val resolver=context.contentResolver
        val values=ContentValues().apply { put(MediaStore.MediaColumns.DISPLAY_NAME,name); put(MediaStore.MediaColumns.MIME_TYPE,"application/octet-stream"); put(MediaStore.MediaColumns.RELATIVE_PATH,directory); put(MediaStore.MediaColumns.IS_PENDING,1) }
        val uri=resolver.insert(MediaStore.Downloads.EXTERNAL_CONTENT_URI,values) ?: throw IOException("无法创建本次日志导出文件")
        try {
            val raw=resolver.openOutputStream(uri,"w") ?: throw IOException("无法打开导出文件")
            BufferedOutputStream(raw,65536).use { DiagnosticBundle.write(it,run,metadata) }
            val published=ContentValues().apply { put(MediaStore.MediaColumns.IS_PENDING,0) }
            if(resolver.update(uri,published,null,null)!=1) throw IOException("日志已写入，但发布失败")
            return "/sdcard/$directory$name"
        } catch(error: Exception) { try { resolver.delete(uri,null,null) } catch(cleanup: RuntimeException) { error.addSuppressed(cleanup) }; throw error }
    }
    @Throws(IOException::class) fun deleteHistoricalLogs(context: Context): Int {
        val ids=ArrayList<Long>(); val resolver=context.contentResolver
        try {
            val cursor=resolver.query(MediaStore.Downloads.EXTERNAL_CONTENT_URI,arrayOf(MediaStore.MediaColumns._ID,MediaStore.MediaColumns.DISPLAY_NAME),MediaStore.MediaColumns.RELATIVE_PATH+"=? AND "+MediaStore.MediaColumns.OWNER_PACKAGE_NAME+"=?",arrayOf(directory,context.packageName),MediaStore.MediaColumns.DATE_ADDED+" DESC, "+MediaStore.MediaColumns._ID+" DESC") ?: throw IOException("无法查询 Keal-VM 历史日志；未继续保存新日志")
            cursor.use { while(it.moveToNext()) { val lower=it.getString(1)?.lowercase(Locale.ROOT) ?: continue; if(lower.endsWith(".log") || lower.endsWith(".txt")) ids.add(it.getLong(0)) } }
        } catch(error: RuntimeException) { throw IOException("无法查询 Keal-VM 历史日志；未继续保存新日志",error) }
        var deleted=0
        for(id in ids) try { val count=resolver.delete(ContentUris.withAppendedId(MediaStore.Downloads.EXTERNAL_CONTENT_URI,id),null,null); if(count!=1) throw IOException("历史日志删除不完整，MediaStore id=$id deleted=$count"); deleted+=count }
        catch(error: RuntimeException) { throw IOException("删除 Keal-VM 历史日志被系统拒绝，MediaStore id=$id",error) }
        return deleted
    }
}
