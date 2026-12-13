package keal.vm.guest;
import java.util.*;
public final class RoleControllerServiceVisibilityPolicyTest {
 static int checks;
 static StackTraceElement f(String c,String m){return new StackTraceElement(c,m,"Original.java",1);}
 static final String ENGINE="com.android.server.pm.ComputerEngine",RCM="android.app.role.RoleControllerManager",ROLE="com.android.role.RoleService",SSM="com.android.server.SystemServiceManager",SS="com.android.server.SystemServer";
 static final StackTraceElement[] SERVICE={f(ENGINE,"queryIntentServicesInternal"),f(RCM,"getRemoteServiceComponentName"),f(RCM,"initializeRemoteServiceComponentName"),f(ROLE,"<init>"),f(SSM,"startService"),f(SS,"startOtherServices")};
 static final StackTraceElement[] GETTER={f("com.android.server.pm.PackageManagerService$IPackageManagerImpl","getPermissionControllerPackageName"),f("android.app.ApplicationPackageManager","getPermissionControllerPackageName"),f(RCM,"getRemoteServiceComponentName"),f(RCM,"initializeRemoteServiceComponentName"),f(ROLE,"<init>"),f(SSM,"startService"),f(SS,"startOtherServices")};
 static String gate(boolean main,boolean pid,boolean unpublished,boolean computer,boolean uid,boolean setting,int user,StackTraceElement[] s){return KealBootstrap.InternalRoleQueryGate.role(main,pid,unpublished,computer,uid,setting,user,s);}
 static void req(boolean b,String m){checks++;if(!b)throw new AssertionError(m);}
 public static void main(String[] args){
  req("permission-controller-service-postpublish".equals(gate(true,true,false,true,true,true,0,SERVICE)),"only exact published RoleController service-resolution stack is allowed");
  for(int i=0;i<SERVICE.length;i++){List<StackTraceElement> x=new ArrayList<>(Arrays.asList(SERVICE));x.remove(i);req(gate(true,true,false,true,true,true,0,x.toArray(new StackTraceElement[0]))==null,"each service-resolution stack frame required");StackTraceElement[] y=SERVICE.clone();y[i]=f("com.example.Foreign",SERVICE[i].getMethodName());req(gate(true,true,false,true,true,true,0,y)==null,"lookalike service stack rejected");}
  for(int bit=0;bit<6;bit++){boolean[] b={true,true,false,true,true,true};b[bit]=!b[bit];req(gate(b[0],b[1],b[2],b[3],b[4],b[5],0,SERVICE)==null,"all caller, owner and setting identity predicates required");}
  for(int u:new int[]{-1,1,10})req(gate(true,true,false,true,true,true,u,SERVICE)==null,"user zero only");
  req(gate(true,true,true,true,true,true,0,SERVICE)==null,"post-publish path cannot run before package service publication");
  req(gate(true,true,false,true,true,true,0,GETTER).equals("permission-controller-postpublish"),"original role-name getter path remains separate");
  StackTraceElement[] activity={f(ENGINE,"queryIntentActivitiesInternal"),f(RCM,"getRemoteServiceComponentName"),f(RCM,"initializeRemoteServiceComponentName"),f(ROLE,"<init>"),f(SSM,"startService"),f(SS,"startOtherServices")};
  req(gate(true,true,false,true,true,true,0,activity)==null,"activity queries cannot use service-only visibility path");
  StackTraceElement[] noCtor=SERVICE.clone();noCtor[3]=f("com.android.server.SystemServer","startOtherServices");req(gate(true,true,false,true,true,true,0,noCtor)==null,"service query outside RoleService construction rejected");
  System.out.println("PASS: "+checks+" original RoleController service visibility policy checks; exact post-publication constructor service-query stack only");
 }
}
