import android.os.IBinder;
import java.lang.reflect.*;
import java.io.*;
public final class OriginalHealthProbe {
 public static void main(String[] args) throws Exception {
  try {
   Object endpoint=Class.forName("android.os.ServiceManager").getMethod("checkService",String.class).invoke(null,"android.hardware.health.IHealth/default");
   if(!(endpoint instanceof IBinder))throw new AssertionError("Original HAL not live");
   Class<?> api=Class.forName("android.hardware.health.IHealth");Object health=Class.forName("android.hardware.health.IHealth$Stub").getMethod("asInterface",IBinder.class).invoke(null,endpoint);
   if(args.length>0&&args[0].equals("updated"))api.getMethod("update").invoke(health);
   Object info=api.getMethod("getHealthInfo").invoke(health);
   StringBuilder text=new StringBuilder();for(Field field:info.getClass().getFields())if(!Modifier.isStatic(field.getModifiers()))text.append(field.getName()).append('=').append(String.valueOf(field.get(info))).append(';');
   System.out.println("ORIGINAL_HEALTH_REAL_RETURN "+text+" source=explicit_test_fixture_not_host_measurement");
   if(args.length>0&&(args[0].equals("fixture")||args[0].equals("updated"))){
    boolean updated=args[0].equals("updated");int level=updated?61:41,status=updated?3:2;Class<?> c=info.getClass();
    if(c.getField("batteryLevel").getInt(info)!=level||!c.getField("batteryPresent").getBoolean(info)||c.getField("batteryStatus").getInt(info)!=status||c.getField("batteryVoltageMillivolts").getInt(info)!=4123||c.getField("batteryTemperatureTenthsCelsius").getInt(info)!=287)throw new AssertionError("Original HAL did not consume exact fixture values");
    if(c.getField("chargerAcOnline").getBoolean(info)==updated||c.getField("batteryCurrentMicroamps").getInt(info)!=(updated?-123456:123456)||c.getField("batteryCurrentAverageMicroamps").getInt(info)!=(updated?-234567:234567))throw new AssertionError("Original HAL charger/current conversion mismatch");
    System.out.println("ORIGINAL_HEALTH_API_VIEW_FIXTURE_OK exact_unmodified_HAL_real_Binder_ART=yes capacity="+level+" status="+status+" changed_snapshot="+updated+" signed_current_exact=yes charger_exact=yes voltage_mV=4123 temp_tenths_C=287 actual_host_measurement_verified=no");
   }
   System.out.flush();System.exit(0);
  }catch(Throwable failure){failure.printStackTrace();System.err.flush();System.exit(72);}
 }
}
