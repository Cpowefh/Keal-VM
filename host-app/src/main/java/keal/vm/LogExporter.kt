package keal.vm

import android.content.*
import android.os.Environment
import android.provider.MediaStore
import java.io.*
import java.text.SimpleDateFormat
import java.util.*

object LogExporter {
    private val directory=Environment.DIRECTORY_DOWNLOADS+"/Keal-Vm/"
    data class Result(val path: String, val cleanupWarning: String?)
    private val exportName=Regex("""[0-9]{8}-[0-9]{6}-[0-9]{3}-v[0-9]+[.]log""")
    @Throws(IOException::class) fun export(context: Context,run: File,metadata: String): Result {
        val stamp=SimpleDateFormat("yyyyMMdd-HHmmss-SSS",Locale.ROOT).format(Date())
        val version=try { context.packageManager.getPackageInfo(context.packageName,0).longVersionCode } catch(e: android.content.pm.PackageManager.NameNotFoundException) { throw IOException("无法读取当前安装版本，拒绝生成无版本日志名",e) }
        val name="$stamp-v${version.toString().padStart(3, '0')}.log"; val resolver=context.contentResolver
        val values=ContentValues().apply { put(MediaStore.MediaColumns.DISPLAY_NAME,name); put(MediaStore.MediaColumns.MIME_TYPE,"application/octet-stream"); put(MediaStore.MediaColumns.RELATIVE_PATH,directory); put(MediaStore.MediaColumns.IS_PENDING,1) }
        val uri=resolver.insert(MediaStore.Downloads.EXTERNAL_CONTENT_URI,values) ?: throw IOException("无法创建本次日志导出文件")
        try {
            val raw=resolver.openOutputStream(uri,"w") ?: throw IOException("无法打开导出文件")
            BufferedOutputStream(raw,65536).use { DiagnosticBundle.write(it,run,metadata) }
            val published=ContentValues().apply { put(MediaStore.MediaColumns.IS_PENDING,0) }
            if(resolver.update(uri,published,null,null)!=1) throw IOException("日志已写入，但发布失败")
        } catch(error: Exception) {
            // Until publication, only the incomplete row belongs to this attempt.
            try { resolver.delete(uri,null,null) } catch(cleanup: RuntimeException) { error.addSuppressed(cleanup) }
            throw error
        }
        // Never turn a cleanup failure into a rollback of a published export.
        val warning=try {
            prunePublishedLogs(context,ContentUris.parseId(uri))
            null
        } catch(e: Exception) { e.message ?: e.javaClass.simpleName }
        return Result("/sdcard/$directory$name",warning)
    }

    // Match only this app's timestamped logs, never an APK or unrelated text.
    // Keep the new row and the two most recent previous exports.
    private fun prunePublishedLogs(context: Context,currentId: Long) {
        val media=MediaStore.Downloads.EXTERNAL_CONTENT_URI
        val resolver=context.contentResolver
        val id=MediaStore.MediaColumns._ID
        val name=MediaStore.MediaColumns.DISPLAY_NAME
        val where="${MediaStore.MediaColumns.RELATIVE_PATH}=? AND ${MediaStore.MediaColumns.OWNER_PACKAGE_NAME}=? AND ${MediaStore.MediaColumns.IS_PENDING}=0"
        val args=arrayOf(directory,context.packageName)
        val old=ArrayList<Pair<Long,String>>()
        val cursor=resolver.query(media,arrayOf(id,name),where,args,"${MediaStore.MediaColumns.DATE_ADDED} DESC, $id DESC")
            ?: throw IOException("无法查询已发布的历史日志")
        cursor.use {
            while(it.moveToNext()) {
                val rowId=it.getLong(0)
                val filename=it.getString(1) ?: continue
                if(rowId!=currentId && exportName.matches(filename)) old.add(rowId to filename)
            }
        }
        for((rowId,filename) in old.drop(2)) {
            val count=resolver.delete(ContentUris.withAppendedId(media,rowId),"$where AND $name=?",args+filename)
            if(count!=1) throw IOException("历史日志已变化或无法删除，MediaStore id=$rowId")
        }
    }
}
