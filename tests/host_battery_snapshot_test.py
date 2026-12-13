#!/usr/bin/env python3
"""Production Kotlin conversion with explicit JVM Android-API fixtures; NOT host measurements."""
from pathlib import Path
import subprocess,sys,tempfile
r=Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix='keal_vm-battery-') as temp:
 d=Path(temp);(d/'android/content').mkdir(parents=True);(d/'android/os').mkdir();classes=d/'classes';classes.mkdir()
 (d/'android/content/Intent.java').write_text('''package android.content; import java.util.*; public class Intent {
 private final Map<String,Object> data=new HashMap<>();
 public Intent putExtra(String k,int v){data.put(k,v);return this;} public Intent putExtra(String k,boolean v){data.put(k,v);return this;} public Intent putExtra(String k,String v){data.put(k,v);return this;}
 public boolean hasExtra(String k){return data.containsKey(k);}public int getIntExtra(String k,int fallback){Object v=data.get(k);return v instanceof Integer?(Integer)v:fallback;}public boolean getBooleanExtra(String k,boolean fallback){Object v=data.get(k);return v instanceof Boolean?(Boolean)v:fallback;}public String getStringExtra(String k){return (String)data.get(k);}}
''')
 (d/'android/os/BatteryManager.java').write_text('''package android.os;import java.util.*;public class BatteryManager {
 public static final String EXTRA_LEVEL="level",EXTRA_SCALE="scale",EXTRA_PRESENT="present",EXTRA_STATUS="status",EXTRA_HEALTH="health",EXTRA_VOLTAGE="voltage",EXTRA_TEMPERATURE="temperature",EXTRA_TECHNOLOGY="technology";
 public static final int BATTERY_STATUS_UNKNOWN=1,BATTERY_STATUS_CHARGING=2,BATTERY_STATUS_DISCHARGING=3,BATTERY_STATUS_NOT_CHARGING=4,BATTERY_STATUS_FULL=5;
 public static final int BATTERY_HEALTH_UNKNOWN=1,BATTERY_HEALTH_GOOD=2,BATTERY_HEALTH_OVERHEAT=3,BATTERY_HEALTH_DEAD=4,BATTERY_HEALTH_OVER_VOLTAGE=5,BATTERY_HEALTH_UNSPECIFIED_FAILURE=6,BATTERY_HEALTH_COLD=7;
 public static final int BATTERY_PROPERTY_CHARGE_COUNTER=1,BATTERY_PROPERTY_CURRENT_NOW=2,BATTERY_PROPERTY_CURRENT_AVERAGE=3;
 public final Map<Integer,Integer> values=new HashMap<>();public boolean fail;public int getIntProperty(int k){if(fail)throw new UnsupportedOperationException();return values.getOrDefault(k,Integer.MIN_VALUE);}}
''')
 source='''package keal.vm
import android.content.Intent
import android.os.BatteryManager as B
fun main() {
 var count=0
 fun expect(test: Boolean) { check(test);count++ }
 fun encode(i: Intent,b: B?=null)=HostBatterySnapshot.files(i,b)
 expect(encode(Intent())==mapOf("type" to "Battery"))
 val base=Intent().putExtra(B.EXTRA_LEVEL,73).putExtra(B.EXTRA_SCALE,100).putExtra(B.EXTRA_PRESENT,true).putExtra(B.EXTRA_STATUS,B.BATTERY_STATUS_CHARGING).putExtra(B.EXTRA_HEALTH,B.BATTERY_HEALTH_GOOD).putExtra(B.EXTRA_VOLTAGE,4200).putExtra(B.EXTRA_TEMPERATURE,315).putExtra(B.EXTRA_TECHNOLOGY,"Li-ion")
 val b=B();b.values[B.BATTERY_PROPERTY_CURRENT_NOW]=-123456;b.values[B.BATTERY_PROPERTY_CURRENT_AVERAGE]=234567;b.values[B.BATTERY_PROPERTY_CHARGE_COUNTER]=4567890
 val output=encode(base,b)
 for((key,value) in mapOf("capacity" to "73","present" to "1","status" to "Charging","health" to "Good","voltage_now" to "4200000","temp" to "315","technology" to "Li-ion","current_now" to "-123456","current_avg" to "234567","charge_counter" to "4567890"))expect(output[key]==value)
 for((value,text) in mapOf(1 to "Unknown",2 to "Charging",3 to "Discharging",4 to "Not charging",5 to "Full",99 to "Unknown"))expect(encode(Intent().putExtra(B.EXTRA_STATUS,value))["status"]==text)
 for((value,text) in mapOf(1 to "Unknown",2 to "Good",3 to "Overheat",4 to "Dead",5 to "Over voltage",6 to "Unspecified failure",7 to "Cold",99 to "Unknown"))expect(encode(Intent().putExtra(B.EXTRA_HEALTH,value))["health"]==text)
 for((level,scale) in listOf(-1 to 100,101 to 100,50 to 0,50 to -1))expect("capacity" !in encode(Intent().putExtra(B.EXTRA_LEVEL,level).putExtra(B.EXTRA_SCALE,scale)))
 expect(encode(Intent().putExtra(B.EXTRA_LEVEL,1).putExtra(B.EXTRA_SCALE,2))["capacity"]=="50")
 expect(encode(Intent().putExtra(B.EXTRA_LEVEL,Int.MAX_VALUE).putExtra(B.EXTRA_SCALE,Int.MAX_VALUE))["capacity"]=="100")
 expect(encode(Intent().putExtra(B.EXTRA_VOLTAGE,Int.MAX_VALUE))["voltage_now"]=="2147483647000")
 expect("voltage_now" !in encode(Intent().putExtra(B.EXTRA_VOLTAGE,-1)))
 expect(encode(Intent().putExtra(B.EXTRA_TEMPERATURE,-50))["temp"]=="-50")
 expect("temp" !in encode(Intent().putExtra(B.EXTRA_TEMPERATURE,Int.MIN_VALUE)))
 expect("technology" !in encode(Intent().putExtra(B.EXTRA_TECHNOLOGY,"x\\ny")))
 expect(encode(Intent().putExtra(B.EXTRA_PRESENT,false))["present"]=="0")
 expect(encode(Intent(),B())==mapOf("type" to "Battery"))
 val broken=B();broken.fail=true;expect(encode(Intent(),broken)==mapOf("type" to "Battery"))
 val zero=B();zero.values[B.BATTERY_PROPERTY_CURRENT_NOW]=0;expect(encode(Intent(),zero)["current_now"]=="0")
 val invalid=B();invalid.values[B.BATTERY_PROPERTY_CHARGE_COUNTER]=-1;expect("charge_counter" !in encode(Intent(),invalid))
 println("HOST_BATTERY_SNAPSHOT_KOTLIN_OK checks=$count production_converter=yes unknown_and_unsupported_not_fabricated=yes percent_and_micro_units=yes signed_current_preserved=yes explicit_JVM_API_fixtures_only=yes actual_host_API_verified=no")
}
'''
 (d/'HostBatterySnapshotTest.kt').write_text(source)
 subprocess.run(['javac','-d',classes,*d.rglob('*.java')],check=True)
 subprocess.run(['bash',r/'scripts/kotlinc.sh','-jvm-target','17','-classpath',str(classes)+':'+str(r/'.toolchain/kotlin-2.1.20/kotlin-stdlib-2.0.21.jar'),'-d',classes,r/'host-app/src/main/java/keal/vm/HostBatterySnapshot.kt',d/'HostBatterySnapshotTest.kt'],check=True)
 subprocess.run(['java','-cp',str(classes)+':'+str(r/'.toolchain/kotlin-2.1.20/kotlin-stdlib-2.0.21.jar'),'keal.vm.HostBatterySnapshotTestKt'],check=True)
