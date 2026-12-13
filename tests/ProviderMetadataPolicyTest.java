package keal.vm.guest;
import java.util.*;
public final class ProviderMetadataPolicyTest {
 static int checks;
 static StackTraceElement f(String c,String m){return new StackTraceElement(c,m,"Original.java",1);}
 static final StackTraceElement[] VALID={f("com.android.providers.settings.SettingsState","cacheSystemPackageNamesAndSystemSignature"),f("com.android.providers.settings.SettingsProvider","onCreate"),f("android.content.ContentProvider","attachInfo"),f("android.app.ActivityThread","installProvider"),f("android.app.ActivityThread","installSystemProviders"),f("com.android.server.am.ContentProviderHelper","installSystemProviders"),f("com.android.server.SystemServer","startOtherServices")};
 static boolean gate(boolean[] b,String method,int count,StackTraceElement[] stack){return KealBootstrap.ProviderMetadataGate.permits(b[0],b[1],b[2],b[3],b[4],method,count,stack);}
 static void require(boolean b,String message){checks++;if(!b)throw new AssertionError(message);}
 public static void main(String[] args){boolean[] ok={true,true,true,true,true};String method="getSetupWizardPackageName";
  require(gate(ok,method,0,VALID),"Only original provider internal metadata");
  for(int mask=0;mask<31;mask++){boolean[] b=new boolean[5];for(int i=0;i<5;i++)b[i]=(mask&(1<<i))!=0;require(!gate(b,method,0,VALID),"No foreign thread/PID/UID/owner/unpublished service");}
  for(int i=0;i<VALID.length;i++){List<StackTraceElement> stack=new ArrayList<>(Arrays.asList(VALID));stack.remove(i);require(!gate(ok,method,0,stack.toArray(new StackTraceElement[0])),"Every exact original frame mandatory");StackTraceElement[] wrong=VALID.clone();wrong[i]=f("com.example.Foreign",VALID[i].getMethodName());require(!gate(ok,method,0,wrong),"Lookalike class not original");}
  for(String m:new String[]{null,"","getPackageInfo","getApplicationInfo","installPackage","setApplicationEnabledSetting","getSetupWizardPackageName$fake"})require(!gate(ok,m,0,VALID),"No inventory reads or mutation adaptation");
  for(int count:new int[]{-1,1,2,10})require(!gate(ok,method,count,VALID),"Exact arity required");
  require(!gate(ok,method,0,null),"Null stack denied");require(!gate(ok,method,0,new StackTraceElement[0]),"Public metadata client query delegates");
  System.out.println("PASS: "+checks+" provider metadata policy checks; original selected PMS field only; no UID permission or public Binder adaptation");
 }
}
