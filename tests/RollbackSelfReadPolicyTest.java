package keal.vm.guest;
import java.util.*;
public final class RollbackSelfReadPolicyTest {
 static int checks;
 static StackTraceElement frame(String c,String m){return new StackTraceElement(c,m,"Original.java",1);}
 static final StackTraceElement[] VALID={frame("com.android.server.pm.UserManagerService","getUsers"),frame("android.os.UserManager","getUsers"),frame("android.os.UserManager","getUserHandles"),frame("com.android.server.rollback.RollbackManagerServiceImpl","<init>"),frame("com.android.server.rollback.RollbackManagerService","onStart"),frame("com.android.server.SystemServiceManager","startService"),frame("com.android.server.SystemServer","startCoreServices"),frame("android.app.ActivityManager","checkComponentPermission")};
 static boolean gate(boolean[] f,int device,String method,String permission,StackTraceElement[] stack){return KealBootstrap.SettingsSelfReadGate.permits(f[0],f[1],f[2],f[3],f[4],f[5],device,method,permission,stack);}
 static void require(boolean v,String message){checks++;if(!v)throw new AssertionError(message);}
 public static void main(String[] args){
  boolean[] ok={true,false,true,true,true,false};String method="checkUidPermission",perm="android.permission.MANAGE_USERS";
  require(gate(ok,0,method,perm,VALID),"Only original already-published rollback bootstrap self read recognized");
  for(int mask=0;mask<64;mask++){boolean[] f=new boolean[6];for(int i=0;i<f.length;i++)f[i]=(mask&(1<<i))!=0;boolean expected=f[0]&&f[2]&&f[3]&&f[4]&&!f[5];require(gate(f,0,method,perm,VALID)==expected,"No foreign thread/PID/UID/target or pre-publication rollback call");}
  for(int i=0;i<VALID.length;i++){List<StackTraceElement> missing=new ArrayList<>(Arrays.asList(VALID));missing.remove(i);require(!gate(ok,0,method,perm,missing.toArray(new StackTraceElement[0])),"Every exact original frame mandatory");StackTraceElement[] spoof=VALID.clone();spoof[i]=frame("com.example.Foreign",VALID[i].getMethodName());require(!gate(ok,0,method,perm,spoof),"No lookalike class");}
  for(String operation:new String[]{"createUser","createUserInternal","removeUser","setUserName","setUserRestriction","grantAdmin"}){List<StackTraceElement> frames=new ArrayList<>(Arrays.asList(VALID));frames.add(frame("com.android.server.pm.UserManagerService",operation));require(!gate(ok,0,method,perm,frames.toArray(new StackTraceElement[0])),"No user mutations");}
  for(int device:new int[]{-1,1,2,1000})require(!gate(ok,device,method,perm,VALID),"No foreign device");
  for(String api:new String[]{null,"","createUser","checkPermission","grantRuntimePermission"})require(!gate(ok,0,api,perm,VALID),"Only read check API");
  for(String permission:new String[]{null,"","android.permission.CREATE_USERS","android.permission.INSTALL_PACKAGES","android.permission.UPDATE_DEVICE_STATS","android.permission.INTERACT_ACROSS_USERS_FULL"})require(!gate(ok,0,method,permission,VALID),"No additional permission grants");
  require(!gate(ok,0,method,perm,new StackTraceElement[0]),"Empty stack denied");
  System.out.println("PASS: "+checks+" rollback bootstrap PID-self read policy checks; original AMS authority only, no UID or stored permission grant, foreign/public/mutation paths unchanged");
 }
}
