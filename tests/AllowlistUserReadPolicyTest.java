package keal.vm.guest;
import java.util.*;
public final class AllowlistUserReadPolicyTest {
 static int checks;
 static StackTraceElement f(String c,String m){return new StackTraceElement(c,m,"Original.java",1);}
 static final StackTraceElement[] VALID={f("com.android.server.pm.UserManagerService","getUserInfo"),f("com.android.server.pm.UserManagerService","checkQueryOrCreateUsersPermission"),f("com.android.server.pm.UserSystemPackageInstaller","getInstallablePackagesForUserId"),f("com.android.server.pm.UserSystemPackageInstaller","installWhitelistedSystemPackages"),f("com.android.server.pm.UserManagerService","installWhitelistedSystemPackages"),f("com.android.server.pm.PackageManagerService","installAllowlistedSystemPackages"),f("com.android.server.pm.PackageManagerService","main"),f("com.android.server.SystemServer","startBootstrapServices"),f("android.app.ActivityManager","checkComponentPermission")};
 static boolean gate(boolean[] bits,int device,String method,String permission,StackTraceElement[] frames){return KealBootstrap.AllowlistUserReadGate.permits(bits[0],bits[1],bits[2],bits[3],bits[4],device,method,permission,frames);}
 static void require(boolean v,String why){checks++;if(!v)throw new AssertionError(why);}
 public static void main(String[] args){
  boolean[] ok={true,true,true,true,true};String method="checkUidPermission",permission="android.permission.MANAGE_USERS";
  require(gate(ok,0,method,permission,VALID),"Exact original first-boot read allowed through AMS self rule");
  for(int mask=0;mask<31;mask++){boolean[] bits=new boolean[5];for(int i=0;i<5;i++)bits[i]=(mask&(1<<i))!=0;require(!gate(bits,0,method,permission,VALID),"No foreign caller/main/target/published service");}
  for(int i=0;i<VALID.length;i++){List<StackTraceElement> frames=new ArrayList<>(Arrays.asList(VALID));frames.remove(i);require(!gate(ok,0,method,permission,frames.toArray(new StackTraceElement[0])),"All original frames required");StackTraceElement[] wrong=VALID.clone();wrong[i]=f("com.example.Foreign",VALID[i].getMethodName());require(!gate(ok,0,method,permission,wrong),"No lookalike class/method");}
  for(int device:new int[]{-1,1,2,1000})require(!gate(ok,device,method,permission,VALID),"No foreign device");
  for(String m:new String[]{null,"","checkPermission","createUser","grantRuntimePermission"})require(!gate(ok,0,m,permission,VALID),"Only checkUidPermission");
  for(String p:new String[]{null,"","android.permission.QUERY_USERS","android.permission.CREATE_USERS","android.permission.INSTALL_PACKAGES","android.permission.UPDATE_DEVICE_STATS","android.permission.MANAGE_USERS_FAKE"})require(!gate(ok,0,method,p,VALID),"No new permission scope");
  for(String op:new String[]{"createUser","createUserInternal","removeUser","setUserName","setUserRestriction","grantAdmin"}){List<StackTraceElement> frames=new ArrayList<>(Arrays.asList(VALID));frames.add(f("com.android.server.pm.UserManagerService",op));require(!gate(ok,0,method,permission,frames.toArray(new StackTraceElement[0])),"Read does not authorize user mutation");}
  require(!gate(ok,0,method,permission,null),"Null stack denied");require(!gate(ok,0,method,permission,new StackTraceElement[0]),"Empty stack denied");
  System.out.println("PASS: "+checks+" allowlist first-boot PID-self read policy checks; exact original metadata-read stack only; actual AMS authority no UID grant, foreign/public/mutation paths delegate");
 }
}
