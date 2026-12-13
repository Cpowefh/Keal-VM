package keal.vm.guest;
import java.util.*;
public final class ProviderRestrictionsPolicyTest {
 static int checks;
 static StackTraceElement f(String c,String m){return new StackTraceElement(c,m,"Original.java",1);}
 static final StackTraceElement[] VALID={f("android.os.UserManager","addUserRestrictionsListener"),f("com.android.providers.settings.SettingsProvider","startWatchingUserRestrictionChanges"),f("com.android.providers.settings.SettingsProvider","lambda$onCreate$0"),f("android.os.Handler","handleCallback"),f("android.os.Handler","dispatchMessage"),f("android.os.Looper","loop"),f("android.os.HandlerThread","run")};
 static boolean gate(boolean[] b,String m,int n,StackTraceElement[] s){return KealBootstrap.ProviderRestrictionsGate.permits(b[0],b[1],b[2],b[3],b[4],m,n,s);}
 static void require(boolean b,String why){checks++;if(!b)throw new AssertionError(why);}
 public static void main(String[] args){boolean[] ok={true,true,true,true,true};String m="addUserRestrictionsListener";
  require(gate(ok,m,1,VALID),"Exact original provider handler subscription");
  for(int mask=0;mask<31;mask++){boolean[] b=new boolean[5];for(int i=0;i<5;i++)b[i]=(mask&(1<<i))!=0;require(!gate(b,m,1,VALID),"Require original self caller, handler, UMS owner and actual provider callback");}
  for(int i=0;i<VALID.length;i++){List<StackTraceElement> s=new ArrayList<>(Arrays.asList(VALID));s.remove(i);require(!gate(ok,m,1,s.toArray(new StackTraceElement[0])),"Every original frame mandatory");StackTraceElement[] wrong=VALID.clone();wrong[i]=f("com.example.Foreign",VALID[i].getMethodName());require(!gate(ok,m,1,wrong),"No lookalike class");}
  for(String method:new String[]{null,"","addListener","removeUserRestrictionsListener","setUserRestriction","createUser","grantAdmin","asBinder"})require(!gate(ok,method,1,VALID),"No mutation or other API");
  for(int n:new int[]{-1,0,2,3,1000})require(!gate(ok,m,n,VALID),"Exact argument count");
  for(String c:new String[]{"android.os.UserManager","com.android.server.pm.UserManagerService"})for(String op:new String[]{"createUser","removeUser","setUserRestriction","grantAdmin"}){List<StackTraceElement> s=new ArrayList<>(Arrays.asList(VALID));s.add(f(c,op));require(!gate(ok,m,1,s.toArray(new StackTraceElement[0])),"No mutation in surrounding call stack");}
  require(!gate(ok,m,1,null),"Null stack denied");require(!gate(ok,m,1,new StackTraceElement[0]),"Public subscription delegates unchanged");
  System.out.println("PASS: "+checks+" provider restrictions original-local-subscription policy checks; no restriction writes or UID/permission grant");
 }
}
