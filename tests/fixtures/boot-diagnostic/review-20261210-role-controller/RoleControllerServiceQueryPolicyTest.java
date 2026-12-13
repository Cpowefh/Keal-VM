package keal.vm.guest;
import java.util.*;
public final class RoleControllerServiceQueryPolicyTest {
 static int checks;static StackTraceElement f(String c,String m){return new StackTraceElement(c,m,"Original.java",1);}
 static final String APM="android.app.ApplicationPackageManager",RCM="android.app.role.RoleControllerManager",ROLE="com.android.role.RoleService",SSM="com.android.server.SystemServiceManager",SS="com.android.server.SystemServer";
 static StackTraceElement[] STACK={f(APM,"resolveServiceAsUser"),f(RCM,"getRemoteServiceComponentName"),f(RCM,"initializeRemoteServiceComponentName"),f(ROLE,"<init>"),f(SSM,"startService"),f(SS,"startOtherServices")};
 static boolean gate(boolean main,boolean pid,boolean uid,boolean owner,String method,String action,long flags,int user,StackTraceElement[] stack){return KealBootstrap.RoleControllerServiceQueryGate.permits(main,pid,uid,owner,method,action,flags,user,stack);}
 static void req(boolean b,String m){checks++;if(!b)throw new AssertionError(m);}
 public static void main(String[] args){long originalFlags=0;
  req(gate(true,true,true,true,"resolveService","android.app.role.RoleControllerService",originalFlags,0,STACK),"exact RoleController zero-flag service resolve permitted");
  for(int i=0;i<STACK.length;i++){List<StackTraceElement>x=new ArrayList<>(Arrays.asList(STACK));x.remove(i);req(!gate(true,true,true,true,"resolveService","android.app.role.RoleControllerService",systemOnly,0,x.toArray(new StackTraceElement[0])),"each exact stack frame required");StackTraceElement[]y=STACK.clone();y[i]=f("com.example.Foreign",STACK[i].getMethodName());req(!gate(true,true,true,true,"resolveService","android.app.role.RoleControllerService",systemOnly,0,y),"lookalike stack rejected");}
  req(gate(true,true,true,true,"queryIntentServices","android.app.role.RoleControllerService",systemOnly,0,STACK),"exact RoleController service-list query also permitted");
  for(String method:new String[]{null,"","getPermissionControllerPackageName","insert","update"})req(!gate(true,true,true,true,method,"android.app.role.RoleControllerService",systemOnly,0,STACK),"only original service-resolution APIs accepted");
  for(String action:new String[]{null,"","android.intent.action.MAIN","android.app.role.OtherService"})req(!gate(true,true,true,true,"resolveService",action,systemOnly,0,STACK),"only original RoleController service action accepted");
  req(!gate(true,true,true,true,"resolveService","android.app.role.RoleControllerService",0,0,STACK),"system-only match flag required");
  for(int user:new int[]{-1,1,10})req(!gate(true,true,true,true,"resolveService","android.app.role.RoleControllerService",systemOnly,user,STACK),"user zero only");
  req(!gate(false,true,true,true,"resolveService","android.app.role.RoleControllerService",systemOnly,0,STACK),"main thread required");
  req(!gate(true,false,true,true,"resolveService","android.app.role.RoleControllerService",systemOnly,0,STACK),"self PID required");
  req(!gate(true,true,false,true,"resolveService","android.app.role.RoleControllerService",systemOnly,0,STACK),"self UID required");
  req(!gate(true,true,true,false,"resolveService","android.app.role.RoleControllerService",systemOnly,0,STACK),"original registered PMS owner required");
  System.out.println("PASS: "+checks+" exact RoleController service-resolution policy checks; no public query or nonselected package exception");
 }
}
