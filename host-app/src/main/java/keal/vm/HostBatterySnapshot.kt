package keal.vm

import android.content.Intent
import android.os.BatteryManager

/** Conversion units follow ACTION_BATTERY_CHANGED and BatteryManager APIs.
 * Enum mappings are explicit: unknown is not good/full/discharging. */
internal object HostBatterySnapshot {
    fun files(intent: Intent,manager: BatteryManager?): Map<String,String> {
        val fields=linkedMapOf("type" to "Battery")
        fun extra(key: String,write: (Int)->Unit) { if(intent.hasExtra(key)) write(intent.getIntExtra(key,Int.MIN_VALUE)) }
        extra(BatteryManager.EXTRA_LEVEL) { level ->
            val scale=intent.getIntExtra(BatteryManager.EXTRA_SCALE,-1)
            if(scale>0 && level in 0..scale) fields["capacity"]=(level.toLong()*100/scale).toString()
        }
        if(intent.hasExtra(BatteryManager.EXTRA_PRESENT)) fields["present"]=if(intent.getBooleanExtra(BatteryManager.EXTRA_PRESENT,false)) "1" else "0"
        extra(BatteryManager.EXTRA_STATUS) { value -> fields["status"]=when(value) {
            BatteryManager.BATTERY_STATUS_CHARGING->"Charging";BatteryManager.BATTERY_STATUS_DISCHARGING->"Discharging"
            BatteryManager.BATTERY_STATUS_NOT_CHARGING->"Not charging";BatteryManager.BATTERY_STATUS_FULL->"Full";else->"Unknown"
        } }
        extra(BatteryManager.EXTRA_HEALTH) { value -> fields["health"]=when(value) {
            BatteryManager.BATTERY_HEALTH_GOOD->"Good";BatteryManager.BATTERY_HEALTH_OVERHEAT->"Overheat"
            BatteryManager.BATTERY_HEALTH_DEAD->"Dead";BatteryManager.BATTERY_HEALTH_OVER_VOLTAGE->"Over voltage"
            BatteryManager.BATTERY_HEALTH_UNSPECIFIED_FAILURE->"Unspecified failure";BatteryManager.BATTERY_HEALTH_COLD->"Cold";else->"Unknown"
        } }
        extra(BatteryManager.EXTRA_VOLTAGE) { if(it>=0) fields["voltage_now"]=(it.toLong()*1000).toString() }
        extra(BatteryManager.EXTRA_TEMPERATURE) { if(it!=Int.MIN_VALUE) fields["temp"]=it.toString() }
        intent.getStringExtra(BatteryManager.EXTRA_TECHNOLOGY)?.takeIf { it.isNotEmpty() && !it.contains('\n') && !it.contains('\r') }?.let { fields["technology"]=it }
        // Current/charge units are already microamps/microamp-hours. API sentinel
        // is Int.MIN_VALUE for target>=28; absence must NOT become a zero reading.
        for((property,name) in listOf(BatteryManager.BATTERY_PROPERTY_CURRENT_NOW to "current_now",BatteryManager.BATTERY_PROPERTY_CURRENT_AVERAGE to "current_avg",BatteryManager.BATTERY_PROPERTY_CHARGE_COUNTER to "charge_counter")) {
            try { manager?.getIntProperty(property)?.takeIf { it!=Int.MIN_VALUE && (name!="charge_counter" || it>=0) }?.let { fields[name]=it.toString() } } catch(_: RuntimeException) { /* unsupported */ }
        }
        return fields
    }
}
