package keal.vm.guest;
import java.util.*;
public final class CoreAttributionCheckPackagePolicyTest {
 static int checks;
 static StackTraceElement f(String c,String m){return new StackTraceElement(c,m,"Original.java",1);}
 static final StackTraceElement[] VALID={
  f("android.app.AppOpsManager","checkPackage"),
  f("android.content.ContentProvider","getCallingAttributionSource"),
  f("android.content.ContentProvider","getCallingPackage"),
  f("com.android.providers.settings.SettingsProvider","getCallingApplicationInfoOrThrow"),
  f("com.android.providers.settings.SettingsProvider","enforceSettingReadable"),
  f("com.android.providers.settings.SettingsProvider","getGlobalSetting"),
  f("com.android.providers.settings.SettingsProvider","call"),
  f("android.content.ContentProvider","call"),
  f("android.content.ContentProvider$Transport","call"),
  f("android.provider.Settings$NameValueCache","getStringForUser"),
  f("android.provider.Settings$Global","getStringForUser"),
  f("android.provider.Settings$Global","getString"),
  f("com.android.server.am.ActivityManagerConstants","updateConstants"),
  f("com.android.server.am.ActivityManagerConstants","start"),
  f("com.android.server.am.ContentProviderHelper","installSystemProviders"),
  f("com.android.server.SystemServer","startOtherServices")
 };
 static final StackTraceElement[] CONFIG={
  f("android.app.AppOpsManager","checkPackage"),f("android.content.ContentProvider","getCallingAttributionSource"),f("android.content.ContentProvider","getCallingPackage"),f("com.android.providers.settings.SettingsProvider","resolveCallingPackage"),f("com.android.providers.settings.SettingsProvider","reportDeviceConfigAccess"),f("com.android.providers.settings.SettingsProvider","call"),f("android.content.ContentProvider","call"),f("android.content.ContentProvider$Transport","call"),f("android.provider.Settings$NameValueCache","getStringsForPrefixStripPrefix"),f("android.provider.Settings$Config","getStrings"),f("android.provider.Settings$Config","getStrings"),f("android.provider.SettingsConfigDataStore","getProperties"),f("android.provider.DeviceConfig","getPropertiesWithoutOverrides"),f("android.provider.DeviceConfig","getProperties"),f("com.android.server.am.ActivityManagerConstants","loadDeviceConfigConstants"),f("com.android.server.am.ActivityManagerConstants","start"),f("com.android.server.am.ContentProviderHelper","installSystemProviders"),f("com.android.server.SystemServer","startOtherServices")
 };
 static boolean gate(boolean main,boolean pid,boolean uid,boolean provider,boolean service,int actualUid,int queryUid,String method,String pkg,StackTraceElement[] frames){return KealBootstrap.CoreAttributionCheckPackageGate.permits(main,pid,uid,provider,service,actualUid,queryUid,method,pkg,frames);}
 static void req(boolean b,String why){checks++;if(!b)throw new AssertionError(why);}
 static boolean good(){return gate(true,true,true,true,true,10353,10353,"checkPackage","android",VALID);}
 public static void main(String[] args){
  req(good(),"only the exact core self-read call path is adapted");
  for(int i=0;i<VALID.length;i++){
   List<StackTraceElement> missing=new ArrayList<>(Arrays.asList(VALID));missing.remove(i);
   req(!gate(true,true,true,true,true,10353,10353,"checkPackage","android",missing.toArray(new StackTraceElement[0])),"every original framework frame is required");
   StackTraceElement[] wrong=VALID.clone();wrong[i]=f("com.example.Foreign",VALID[i].getMethodName());
   req(!gate(true,true,true,true,true,10353,10353,"checkPackage","android",wrong),"lookalike frame rejected");
  }
  req(!gate(false,true,true,true,true,10353,10353,"checkPackage","android",VALID),"system-server main thread required");
  req(!gate(true,false,true,true,true,10353,10353,"checkPackage","android",VALID),"self PID required");
  req(!gate(true,true,false,true,true,10353,10353,"checkPackage","android",VALID),"self UID required");
  req(!gate(true,true,true,false,true,10353,10353,"checkPackage","android",VALID),"exact original SettingsProvider required");
  req(!gate(true,true,true,true,false,10353,10353,"checkPackage","android",VALID),"original registered AppOps owner required");
  req(!gate(true,true,true,true,true,10353,1000,"checkPackage","android",VALID),"query must use actual app UID");
  req(!gate(true,true,true,true,true,10353,10353,"checkOp","android",VALID),"only checkPackage API accepted");
  for(String pkg:new String[]{null,"","keal.vm","com.android.providers.settings","system"})req(!gate(true,true,true,true,true,10353,10353,"checkPackage",pkg,VALID),"only core package association accepted");
  req(!gate(true,true,true,true,true,10353,10353,"checkPackage","android",null),"null stack denied");
  req(!gate(true,true,true,true,true,10353,10353,"checkPackage","android",new StackTraceElement[0]),"unrelated calls delegate unchanged");
  List<StackTraceElement[]> paths=new ArrayList<>();paths.add(VALID);paths.add(CONFIG);
  for(String getter:new String[]{"updateActivityStartsLoggingEnabled","updateForegroundServiceStartsLoggingEnabled","updateForceEnablePssProfiling","updateEnableAutomaticSystemServerHeapDumps"}){
   List<StackTraceElement> path=new ArrayList<>(Arrays.asList(VALID));path.set(12,f("com.android.server.am.ActivityManagerConstants",getter));path.add(12,f("android.provider.Settings$Global","getInt"));paths.add(path.toArray(new StackTraceElement[0]));
  }
  for(String scalar:new String[]{"getLong","getInt","getBoolean"}){
   List<StackTraceElement> path=new ArrayList<>(Arrays.asList(CONFIG));path.remove(14);
   path.addAll(14,Arrays.asList(f("android.provider.DeviceConfig","getProperty"),f("android.provider.DeviceConfig",scalar),f("com.android.server.am.DropboxRateLimiter","init"),f("com.android.server.am.ActivityManagerService","initDropboxRateLimiter")));paths.add(path.toArray(new StackTraceElement[0]));
  }
  for(String table:new String[]{"Secure","System","Global"}){
   StackTraceElement[] core=VALID.clone();core[5]=f("com.android.providers.settings.SettingsProvider","get"+table+"Setting");core[10]=f("android.provider.Settings$"+table,"getStringForUser");core[11]=f("com.android.server.am.CoreSettingsObserver","populateSettings");core[12]=f("com.android.server.am.CoreSettingsObserver","sendCoreSettings");core[13]=f("com.android.server.am.CoreSettingsObserver","<init>");paths.add(core);
  }
  for(String scalar:new String[]{"getLong","getInt","getFloat","getBoolean","getString"}){
   List<StackTraceElement> core=new ArrayList<>(Arrays.asList(CONFIG));core.remove(15);core.remove(14);core.addAll(14,Arrays.asList(f("android.provider.DeviceConfig","getProperty"),f("android.provider.DeviceConfig",scalar),f("com.android.server.am.CoreSettingsObserver","populateSettingsFromDeviceConfig"),f("com.android.server.am.CoreSettingsObserver","sendCoreSettings"),f("com.android.server.am.CoreSettingsObserver","<init>")));paths.add(core.toArray(new StackTraceElement[0]));
  }
  List<StackTraceElement> development=new ArrayList<>(Arrays.asList(VALID));development.set(12,f("com.android.server.am.ContentProviderHelper$DevelopmentSettingsObserver","onChange"));development.set(13,f("com.android.server.am.ContentProviderHelper$DevelopmentSettingsObserver","<init>"));development.add(12,f("android.provider.Settings$Global","getInt"));paths.add(development.toArray(new StackTraceElement[0]));
  List<StackTraceElement> mapper=new ArrayList<>(Arrays.asList(VALID));mapper.set(12,f("com.android.server.am.SettingsToPropertiesMapper","updatePropertyFromSetting"));mapper.set(13,f("com.android.server.am.SettingsToPropertiesMapper","updatePropertiesFromSettings"));mapper.add(14,f("com.android.server.am.SettingsToPropertiesMapper","start"));paths.add(mapper.toArray(new StackTraceElement[0]));
  List<StackTraceElement> freezer=new ArrayList<>(Arrays.asList(VALID));freezer.set(12,f("com.android.server.am.CachedAppOptimizer","updateUseFreezer"));freezer.set(13,f("com.android.server.am.CachedAppOptimizer","init"));freezer.add(14,f("com.android.server.am.OomAdjuster","initSettings"));paths.add(freezer.toArray(new StackTraceElement[0]));
  List<StackTraceElement> freezerConfig=new ArrayList<>(Arrays.asList(CONFIG));freezerConfig.remove(15);freezerConfig.remove(14);freezerConfig.addAll(14,Arrays.asList(f("android.provider.DeviceConfig","getProperty"),f("android.provider.DeviceConfig","getBoolean"),f("com.android.server.am.CachedAppOptimizer","updateUseFreezer"),f("com.android.server.am.CachedAppOptimizer","init"),f("com.android.server.am.OomAdjuster","initSettings")));paths.add(freezerConfig.toArray(new StackTraceElement[0]));
  List<StackTraceElement> lifecycle=new ArrayList<>(Arrays.asList(CONFIG).subList(0,14));lifecycle.addAll(Arrays.asList(f("android.provider.DeviceConfig","getProperty"),f("android.provider.DeviceConfig","getBoolean"),f("com.android.server.deviceconfig.DeviceConfigInit$Lifecycle","onStart"),f("com.android.server.SystemServiceManager","startService"),f("com.android.server.SystemServer","startOtherServices")));paths.add(lifecycle.toArray(new StackTraceElement[0]));
  List<StackTraceElement> ecm=new ArrayList<>(Arrays.asList(CONFIG).subList(0,14));ecm.addAll(Arrays.asList(f("com.android.permission.jarjar.android.permission.flags.FeatureFlagsImpl","load_overrides_permissions"),f("com.android.permission.jarjar.android.permission.flags.FeatureFlagsImpl","enhancedConfirmationInCallApisEnabled"),f("com.android.permission.jarjar.android.permission.flags.Flags","enhancedConfirmationInCallApisEnabled"),f("com.android.ecm.EnhancedConfirmationManagerLocalImpl","<init>"),f("com.android.ecm.EnhancedConfirmationService","<init>"),f("com.android.server.SystemServiceManager","startService"),f("com.android.server.SystemServer","startOtherServices")));paths.add(ecm.toArray(new StackTraceElement[0]));
  List<StackTraceElement> vibrator=new ArrayList<>(Arrays.asList(VALID).subList(0,12));vibrator.set(5,f("com.android.providers.settings.SettingsProvider","getSystemSetting"));vibrator.set(10,f("android.provider.Settings$System","getStringForUser"));vibrator.set(11,f("android.provider.Settings$System","getIntForUser"));
  String[] vibrationTail={"com.android.server.vibrator.VibrationSettings#loadSystemSetting","com.android.server.vibrator.VibrationSettings#updateSettings","com.android.server.vibrator.VibrationSettings#update","com.android.server.vibrator.VibrationSettings#<init>","com.android.server.vibrator.VibratorManagerService#<init>","com.android.server.vibrator.VibratorManagerService$Lifecycle#onStart","com.android.server.SystemServiceManager#startService","com.android.server.SystemServer#startOtherServices"};
  for(String item:vibrationTail){int split=item.indexOf('#');vibrator.add(f(item.substring(0,split),item.substring(split+1)));}paths.add(vibrator.toArray(new StackTraceElement[0]));
  for(StackTraceElement[] path:paths){
   req(gate(true,true,true,true,true,10353,10353,"checkPackage","android",path),"Observed Global and DeviceConfig paths accepted");
   for(int i=0;i<path.length;i++){
    List<StackTraceElement> missing=new ArrayList<>(Arrays.asList(path));missing.remove(i);
    req(!gate(true,true,true,true,true,10353,10353,"checkPackage","android",missing.toArray(new StackTraceElement[0])),"Require every frame including duplicate Config getter");
    StackTraceElement[] wrong=path.clone();wrong[i]=f("com.example.Foreign",path[i].getMethodName());
    req(!gate(true,true,true,true,true,10353,10353,"checkPackage","android",wrong),"Reject foreign frame");
   }
   List<StackTraceElement> reverse=new ArrayList<>(Arrays.asList(path));Collections.reverse(reverse);
   req(!gate(true,true,true,true,true,10353,10353,"checkPackage","android",reverse.toArray(new StackTraceElement[0])),"Frame order required");
   for(int mask=0;mask<31;mask++)req(!gate((mask&1)!=0,(mask&2)!=0,(mask&4)!=0,(mask&8)!=0,(mask&16)!=0,10353,10353,"checkPackage","android",path),"All caller/owner gates required");
   for(String c:new String[]{"com.android.providers.settings.SettingsProvider","android.provider.Settings$Config","android.provider.Settings$System","android.provider.Settings$Secure","android.provider.Settings$Global","android.provider.DeviceConfig"})for(String write:new String[]{"putString","setProperties","deleteProperty","resetToDefaults","insert","update","mutateSetting"}){
    List<StackTraceElement> frames=new ArrayList<>(Arrays.asList(path));frames.add(0,f(c,write));
    req(!gate(true,true,true,true,true,10353,10353,"checkPackage","android",frames.toArray(new StackTraceElement[0])),"Mutation surrounding path denied");
   }
   req(!gate(true,true,true,true,true,10353,1000,"checkPackage","android",path),"No virtual system UID");
   req(!gate(true,true,true,true,true,10353,10353,"checkPackage","foreign",path),"No foreign package alias");
   req(!gate(true,true,true,true,true,10353,10353,"noteOp","android",path),"No other AppOps methods");
  }
  System.out.println("PASS: "+checks+" exact core attribution package-check policy checks; no public AppOps replacement, package write, permission grant or UID override");
 }
}
