package keal.vm.guest;
import java.util.*;
public final class RoleControllerServiceQueryPolicyTest {
 static int checks;static StackTraceElement f(String c,String m){return new StackTraceElement(c,m,"Original.java",1);}
 static final StackTraceElement[] VALID={f("android.app.ApplicationPackageManager","resolveServiceAsUser"),f("android.app.role.RoleControllerManager","getRemoteServiceComponentName"),f("android.app.role.RoleControllerManager","initializeRemoteServiceComponentName"),f("com.android.role.RoleService","<init>"),f("com.android.server.SystemServiceManager","startService"),f("com.android.server.SystemServer","startOtherServices")};
 static boolean gate(int mask,String method,String action,long flags,int user,StackTraceElement[] frames){return KealBootstrap.RoleControllerServiceQueryGate.permits((mask&1)!=0,(mask&2)!=0,(mask&4)!=0,(mask&8)!=0,method,action,flags,user,frames);}
 static void req(boolean value){checks++;if(!value)throw new AssertionError("case "+checks);}
 public static void main(String[] args){String action="android.app.role.RoleControllerService";
  req(gate(15,"resolveService",action,0,0,VALID));
  for(int mask=0;mask<15;mask++)req(!gate(mask,"resolveService",action,0,0,VALID));
  for(int i=0;i<VALID.length;i++){List<StackTraceElement> missing=new ArrayList<>(Arrays.asList(VALID));missing.remove(i);req(!gate(15,"resolveService",action,0,0,missing.toArray(new StackTraceElement[0])));StackTraceElement[] wrong=VALID.clone();wrong[i]=f("foreign.Owner",VALID[i].getMethodName());req(!gate(15,"resolveService",action,0,0,wrong));}
  for(String method:new String[]{null,"","queryIntentServices","getPermissionControllerPackageName","setPackageStoppedState","installPackage"})req(!gate(15,method,action,0,0,VALID));
  for(String a:new String[]{null,"","android.intent.action.MAIN","android.app.role.OtherService"})req(!gate(15,"resolveService",a,0,0,VALID));
  for(long flags:new long[]{-1,1,0x100000,Long.MAX_VALUE})req(!gate(15,"resolveService",action,flags,0,VALID));
  for(int user:new int[]{-1,1,10,Integer.MAX_VALUE})req(!gate(15,"resolveService",action,0,user,VALID));
  req(!gate(15,"resolveService",action,0,0,null));
  List<StackTraceElement> reversed=new ArrayList<>(Arrays.asList(VALID));Collections.reverse(reversed);req(!gate(15,"resolveService",action,0,0,reversed.toArray(new StackTraceElement[0])));
  for(String method:new String[]{"installPackage","deletePackage","setPackageStoppedState","grantPermission","revokePermission"}){List<StackTraceElement> mutated=new ArrayList<>(Arrays.asList(VALID));mutated.add(f("com.android.server.pm.PackageManagerService",method));req(!gate(15,"resolveService",action,0,0,mutated.toArray(new StackTraceElement[0])));}
  System.out.println("PASS: ROLE_SERVICE_QUERY_POLICY_OK checks="+checks+" exact_original_constructor_action_zero_flags_user0_owner_required=yes foreign_public_mutation_reversed_paths_denied=yes");
 }
}
