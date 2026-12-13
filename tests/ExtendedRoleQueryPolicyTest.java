package keal.vm.guest;
import java.util.*;
public final class ExtendedRoleQueryPolicyTest {
 static int checks;
 static StackTraceElement frame(String c,String m){return new StackTraceElement(c,m,"Original.java",1);}
 static final String PMS="com.android.server.pm.PackageManagerService",ENGINE="com.android.server.pm.ComputerEngine";
 static String gate(boolean[] f,int u,StackTraceElement[] stack){return KealBootstrap.InternalRoleQueryGate.role(f[0],f[1],f[2],f[3],f[4],f[5],u,stack);}
 static void require(boolean v,String s){checks++;if(!v)throw new AssertionError(s);}
 public static void main(String[] args){
  boolean[] yes={true,true,true,true,true,true};
  StackTraceElement[][] stacks={
   {frame(ENGINE,"getPackageInfo"),frame(PMS,"ensureSystemPackageName"),frame(PMS,"getRequiredServicesExtensionPackageLPr"),frame(PMS,"<init>")},
   {frame(ENGINE,"queryIntentServicesInternal"),frame(PMS,"getRequiredSdkSandboxPackageName"),frame(PMS,"<init>")},
   {frame(ENGINE,"getPackageInfo"),frame(PMS,"<init>")}
  };
  String[] roles={"services-extension","sdk-sandbox","permission-controller-metadata"};
  for(int n=0;n<stacks.length;n++){
   require(roles[n].equals(gate(yes,0,stacks[n])),"actual role query recognized");
   for(int mask=0;mask<63;mask++){boolean[] f=new boolean[6];for(int j=0;j<6;j++)f[j]=(mask&(1<<j))!=0;require(gate(f,0,stacks[n])==null,"all six identity/scope conditions required");}
   for(int u:new int[]{-1,1,10})require(gate(yes,u,stacks[n])==null,"user-zero only");
  }
  require(gate(yes,0,new StackTraceElement[]{frame(ENGINE,"getPackageInfo"),frame(PMS,"getRequiredServicesExtensionPackageLPr"),frame(PMS,"<init>")})==null,"extension requires original ensureSystemPackageName");
  require(gate(yes,0,new StackTraceElement[]{frame(ENGINE,"queryIntentActivitiesInternal"),frame(PMS,"getRequiredSdkSandboxPackageName"),frame(PMS,"<init>")})==null,"SDK sandbox requires service not activity query");
  require(gate(yes,0,new StackTraceElement[]{frame(ENGINE,"getPackageInfo")})==null,"public metadata query does not see selected role exception");
  require(gate(yes,0,new StackTraceElement[]{frame(ENGINE,"queryIntentServicesInternal"),frame(PMS,"getRequiredServicesExtensionPackageLPr"),frame(PMS,"<init>")})==null,"extension wrong query shape rejected");
  System.out.println("PASS: "+checks+" extended constructor-role gates; target names still independently checked against original resource/PMS-selected package and original resolver; no public query exception");
 }
}
