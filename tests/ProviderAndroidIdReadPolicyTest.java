package keal.vm.guest;
import java.util.*;
public final class ProviderAndroidIdReadPolicyTest {
 static int checks;
 static StackTraceElement f(String c,String m){return new StackTraceElement(c,m,"Original.java",1);}
 static final StackTraceElement[] VALID={f("com.android.server.pm.UserManagerService","getUserInfo"),f("android.os.UserManager","getUserInfo"),f("com.android.providers.settings.SettingsProvider$SettingsRegistry","ensureSecureSettingAndroidIdSetLocked"),f("com.android.providers.settings.SettingsProvider$SettingsRegistry","migrateLegacySettingsForUserLocked"),f("com.android.providers.settings.SettingsProvider$SettingsRegistry","migrateAllLegacySettingsIfNeededLocked"),f("com.android.providers.settings.SettingsProvider","onCreate"),f("android.content.ContentProvider","attachInfo"),f("android.app.ActivityThread","installProvider"),f("android.app.ActivityThread","installSystemProviders"),f("com.android.server.am.ContentProviderHelper","installSystemProviders"),f("com.android.server.SystemServer","startOtherServices"),f("android.app.ActivityManager","checkComponentPermission")};
 static boolean gate(boolean[] b,int device,String method,String permission,StackTraceElement[] stack){return KealBootstrap.ProviderAndroidIdReadGate.permits(b[0],b[1],b[2],b[3],b[4],device,method,permission,stack);}
 static void require(boolean v,String why){checks++;if(!v)throw new AssertionError(why);}
 public static void main(String[] args){boolean[] ok={true,true,true,true,true};String method="checkUidPermission",permission="android.permission.MANAGE_USERS";
  require(gate(ok,0,method,permission,VALID),"Only direct original provider initialization query");
  for(int mask=0;mask<31;mask++){boolean[] b=new boolean[5];for(int i=0;i<5;i++)b[i]=(mask&(1<<i))!=0;require(!gate(b,0,method,permission,VALID),"No foreign caller/target/thread/unpublished state");}
  for(int i=0;i<VALID.length;i++){List<StackTraceElement> stack=new ArrayList<>(Arrays.asList(VALID));stack.remove(i);require(!gate(ok,0,method,permission,stack.toArray(new StackTraceElement[0])),"Every real direct frame mandatory");StackTraceElement[] wrong=VALID.clone();wrong[i]=f("com.example.Foreign",VALID[i].getMethodName());require(!gate(ok,0,method,permission,wrong),"No lookalike class");}
  for(int device:new int[]{-1,1,2,1000})require(!gate(ok,device,method,permission,VALID),"No foreign device");
  for(String m:new String[]{null,"","checkPermission","createUser","grantRuntimePermission"})require(!gate(ok,0,m,permission,VALID),"No other API");
  for(String p:new String[]{null,"","android.permission.QUERY_USERS","android.permission.CREATE_USERS","android.permission.WRITE_SECURE_SETTINGS","android.permission.UPDATE_DEVICE_STATS"})require(!gate(ok,0,method,p,VALID),"No other permission");
  for(String op:new String[]{"createUser","removeUser","setUserName","setUserRestriction","grantAdmin"}){List<StackTraceElement> stack=new ArrayList<>(Arrays.asList(VALID));stack.add(f("com.android.server.pm.UserManagerService",op));require(!gate(ok,0,method,permission,stack.toArray(new StackTraceElement[0])),"No user mutation");}
  require(!gate(ok,0,method,permission,null),"Null stack denied");require(!gate(ok,0,method,permission,new StackTraceElement[0]),"Public queries delegate");
  System.out.println("PASS: "+checks+" provider Android-ID initialization user-metadata read policy checks; exact original user metadata query only; no user mutation or UID grant");
 }
}
