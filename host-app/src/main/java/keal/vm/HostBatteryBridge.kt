package keal.vm

import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.os.BatteryManager
import android.os.SystemClock
import java.io.Closeable
import java.io.File
import java.nio.file.Files
import java.nio.file.StandardCopyOption
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit

/** Host API observations, NOT a guest hardware probe and never power control.
 * Immutable generations + atomic pointer. Unsupported extras/properties are absent.
 * No receiver/activity ownership: this object lives only for one boot attempt. */
class HostBatteryBridge(private val context: Context, private val run: File) : Closeable {
    private val directory=File(run,"host_battery")
    private val worker=Executors.newSingleThreadScheduledExecutor { task -> Thread(task,"keal_vm-host-battery").apply { isDaemon=true } }
    private var sequence=0L
    @Synchronized private fun sample() {
        try {
            val battery=context.registerReceiver(null,IntentFilter(Intent.ACTION_BATTERY_CHANGED)) ?: throw java.io.IOException("sticky battery observation unavailable")
            val manager=context.getSystemService(BatteryManager::class.java)
            val now=SystemClock.elapsedRealtime()
            val values=HostBatterySnapshot.files(battery,manager)
            if(!directory.isDirectory && !directory.mkdirs()) throw java.io.IOException("battery snapshot directory")
            val generation=File(directory,"sample-$now-${++sequence}")
            if(!generation.mkdir()) throw java.io.IOException("battery snapshot generation")
            val supply=File(generation,"power_supply/host_battery"); if(!supply.mkdirs()) throw java.io.IOException("battery supply directory")
            for((name,value) in values) File(supply,name).writeText(value+"\n")
            if(battery.hasExtra(BatteryManager.EXTRA_PLUGGED)) {
                val plugged=battery.getIntExtra(BatteryManager.EXTRA_PLUGGED,0)
                for((name,kind,mask) in listOf(Triple("host_ac","Mains",BatteryManager.BATTERY_PLUGGED_AC),Triple("host_usb","USB",BatteryManager.BATTERY_PLUGGED_USB),Triple("host_wireless","Wireless",BatteryManager.BATTERY_PLUGGED_WIRELESS),Triple("host_dock","Dock",BatteryManager.BATTERY_PLUGGED_DOCK))) {
                    val charger=File(generation,"power_supply/$name");if(!charger.mkdir()) throw java.io.IOException("battery charger directory")
                    File(charger,"type").writeText(kind+"\n");File(charger,"online").writeText(if(plugged and mask!=0) "1\n" else "0\n")
                }
            }
            File(generation,"source.txt").writeText("source=host_Android_BatteryManager_ACTION_BATTERY_CHANGED\nobserved_elapsed_ms=$now\nhost_power_control=no\nhost_sysfs_access=no\nunsupported_fields=omitted\n"+values.entries.joinToString("\n") { "${it.key}=${it.value}" }+"\n")
            val pending=File(directory,"current.tmp")
            pending.writeText("HOST_BATTERY_API_V1\n$now\n${generation.name}\n")
            Files.move(pending.toPath(),File(directory,"current").toPath(),StandardCopyOption.ATOMIC_MOVE,StandardCopyOption.REPLACE_EXISTING)
            File(run,"host_battery_snapshot.txt").writeText(File(generation,"source.txt").readText()+"plugged_mask="+battery.getIntExtra(BatteryManager.EXTRA_PLUGGED,-1)+"\n")
            File(run,"host_battery_samples.log").appendText("HOST_BATTERY_API_SAMPLE generation=${generation.name} observed_elapsed_ms=$now "+values.entries.joinToString(";") { "${it.key}=${it.value}" }+";plugged_mask="+battery.getIntExtra(BatteryManager.EXTRA_PLUGGED,-1)+";source=host_Android_API no_host_power_control=yes\n")
            File(run,"host_battery_status.txt").writeText("HOST_BATTERY_SNAPSHOT_AVAILABLE source=host_Android_API observed_elapsed_ms=$now generation=${generation.name} guest_HAL_consumption=not_inferred host_power_control=no\n")
            directory.listFiles()?.filter { it.isDirectory && it.name.startsWith("sample-") && it!=generation && now-(it.name.split('-').getOrNull(1)?.toLongOrNull() ?: now)>120000 }?.forEach { it.deleteRecursively() }
        } catch(error: Exception) {
            File(run,"host_battery_status.txt").writeText("HOST_BATTERY_SNAPSHOT_UNAVAILABLE no_data_fabricated=yes error=${error.javaClass.simpleName}:${error.message}\n")
        }
    }
    fun start(): HostBatteryBridge { sample();worker.scheduleWithFixedDelay({ sample() },20,20,TimeUnit.SECONDS);return this }
    override fun close() {
        worker.shutdownNow()
        var interrupted=Thread.interrupted()
        val deadline=System.nanoTime()+TimeUnit.SECONDS.toNanos(5)
        try {
            while(!worker.isTerminated) {
                val remaining=deadline-System.nanoTime();if(remaining<=0) break
                try { worker.awaitTermination(remaining,TimeUnit.NANOSECONDS) } catch(_: InterruptedException) { interrupted=true }
            }
        } finally { if(interrupted) Thread.currentThread().interrupt() }
    }
}

