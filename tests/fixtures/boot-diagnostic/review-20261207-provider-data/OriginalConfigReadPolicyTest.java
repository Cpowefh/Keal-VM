package keal.vm.guest;
import java.util.*;
public final class OriginalConfigReadPolicyTest {
 static int checks;
 static StackTraceElement f(String c,String m){return new StackTraceElement(c,m,"Original.java",1);}
 static final boolean[] OK={true,true,true,true,true};
 static StackTraceElement[] base(){return new StackTraceElement[]{f("android.provider.Settings$NameValueCache","getStringsForPrefixStripPrefix"),f("android.provider.Settings$Config","getStrings"),f("com.android.server.SystemServer","startOtherServices")};}
 static StackTraceElement[] chain(String... pairs){StackTraceElement[] b=base();StackTraceElement[] out=Arrays.copyOf(b,b.length+pairs.length/2);for(int i=0;i<pairs.length;i+=2)out[b.length+i/2]=f(pairs[i],pairs[i+1]);return out;}
 static boolean gate(boolean[] b,String method,String authority,String operation,String prefix,StackTraceElement[] frames){return KealBootstrap.OriginalConfigReadGate.permitsPrefix(b[0],b[1],b[2],b[3],b[4],method,authority,operation,prefix,frames);}
 static void require(boolean value,String message){checks++;if(!value)throw new AssertionError(message);}
 static StackTraceElement[] constants(){return chain("com.android.server.am.ContentProviderHelper","installSystemProviders","com.android.server.am.ActivityManagerConstants","loadDeviceConfigConstants","com.android.server.am.ActivityManagerConstants","start");}
 static StackTraceElement[] dropbox(){return chain("com.android.server.am.ContentProviderHelper","installSystemProviders","com.android.server.am.DropboxRateLimiter","init","com.android.server.am.ActivityManagerService","initDropboxRateLimiter","com.android.server.am.ActivityManagerConstants","start");}
 static StackTraceElement[] core(){return chain("com.android.server.am.ContentProviderHelper","installSystemProviders","com.android.server.am.CoreSettingsObserver","populateSettingsFromDeviceConfig","com.android.server.am.CoreSettingsObserver","sendCoreSettings","com.android.server.am.CoreSettingsObserver","<init>");}
 static StackTraceElement[] cached(){return chain("com.android.server.am.ContentProviderHelper","installSystemProviders","com.android.server.am.CachedAppOptimizer","init","com.android.server.am.OomAdjuster","initSettings");}
 static StackTraceElement[] deviceLifecycle(){return chain("com.android.server.deviceconfig.DeviceConfigInit$Lifecycle","onStart","com.android.server.SystemServiceManager","startService");}
 static StackTraceElement[] featureFlags(){return chain("com.android.permission.jarjar.android.permission.flags.FeatureFlagsImpl","load_overrides_permissions","com.android.ecm.EnhancedConfirmationManagerLocalImpl","<init>","com.android.ecm.EnhancedConfirmationService","<init>","com.android.server.SystemServiceManager","startService");}
 static void accepted(String prefix,StackTraceElement[] stack,String label){require(gate(OK,"call","settings","LIST_config",prefix,stack),label);}
 static void rejectedVariant(StackTraceElement[] stack,String prefix,String label){for(int i=0;i<stack.length;i++){List<StackTraceElement> missing=new ArrayList<>(Arrays.asList(stack));missing.remove(i);require(!gate(OK,"call","settings","LIST_config",prefix,missing.toArray(new StackTraceElement[0])),label+" requires every frame");StackTraceElement[] forged=stack.clone();forged[i]=f("com.example.Foreign",stack[i].getMethodName());require(!gate(OK,"call","settings","LIST_config",prefix,forged),label+" rejects lookalike frame");}}
 public static void main(String[] args){
  StackTraceElement[][] valid={constants(),dropbox(),core(),cached(),deviceLifecycle(),featureFlags()};
  String[] names={"AMS constants","Dropbox rate limiter","CoreSettingsObserver","CachedAppOptimizer/OomAdjuster","DeviceConfig lifecycle","EnhancedConfirmation FeatureFlags"};
  String[] prefixes={"activity_manager/","dropbox/","activity_manager/","activity_manager/","configuration/","permissions/"};
  for(int i=0;i<valid.length;i++){accepted(prefixes[i],valid[i],names[i]);rejectedVariant(valid[i],prefixes[i],names[i]);}
  for(int mask=0;mask<31;mask++){boolean[] b=new boolean[5];for(int i=0;i<5;i++)b[i]=(mask&(1<<i))!=0;require(!gate(b,"call","settings","LIST_config","activity_manager/",constants()),"all caller/provider identity checks required");}
  for(String method:new String[]{null,"","insert","update","delete","GET_global"})require(!gate(OK,method,"settings","LIST_config","activity_manager/",constants()),"only ContentProvider.call accepted");
  for(String authority:new String[]{null,"","device_config","content"})require(!gate(OK,"call",authority,"LIST_config","activity_manager/",constants()),"only settings authority accepted");
  for(String operation:new String[]{"GET_config","LIST_namespaces_config","GET_global","PUT_config","DELETE_config","RESET_config"})require(!gate(OK,"call","settings",operation,"permissions/",featureFlags()),"LIST_config only; no single-key, namespace or write operation");
  for(String prefix:new String[]{null,"","activity_manager","Activity_Manager/","../","a//","a\n/","a/b/c/",String.join("",Collections.nCopies(257,"a"))+"/"})require(!gate(OK,"call","settings","LIST_config",prefix,constants()),"invalid prefix denied");
  require(!gate(OK,"call","settings","LIST_config","activity_manager/",null),"null stack denied");
  System.out.println("PASS: "+checks+" original SettingsProvider DeviceConfig gate checks; exact LIST_config map operation and six original startup call chains; public attribution and writes unchanged");
 }
}
