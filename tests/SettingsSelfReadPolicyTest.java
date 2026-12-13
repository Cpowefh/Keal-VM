package keal.vm.guest;
import java.util.*;
public final class SettingsSelfReadPolicyTest {
    static int checks;
    static StackTraceElement frame(String c,String m){return new StackTraceElement(c,m,"Original.java",1);}
    static final StackTraceElement[] VALID={frame("com.android.server.pm.UserManagerService","getUsers"),frame("com.android.server.pm.Settings","getUsers"),frame("com.android.server.pm.PackageManagerService","<init>"),frame("android.app.ActivityManager","checkComponentPermission")};
    static boolean gate(boolean[] f,int device,String method,String permission,StackTraceElement[] stack){return KealBootstrap.SettingsSelfReadGate.permits(f[0],f[1],f[2],f[3],f[4],device,method,permission,stack);}
    static void require(boolean v,String message){checks++;if(!v)throw new AssertionError(message);}
    public static void main(String[] args){
        boolean[] ok={true,true,true,true,true};String method="checkUidPermission",perm="android.permission.MANAGE_USERS";
        require(gate(ok,0,method,perm,VALID),"only original constructor Settings->UMS self read recognized");
        for(int mask=0;mask<31;mask++){boolean[] f=new boolean[5];for(int i=0;i<5;i++)f[i]=(mask&(1<<i))!=0;require(!gate(f,0,method,perm,VALID),"wrong thread/PID/UID/target/published service must delegate");}
        for(int device:new int[]{-1,1,2,1000})require(!gate(ok,device,method,perm,VALID),"foreign device must delegate");
        for(String m:new String[]{null,"","checkPermission","createUser","removeUser","checkUidPermission$fake"})require(!gate(ok,0,m,perm,VALID),"other API must delegate");
        for(String p:new String[]{null,"","android.permission.CREATE_USERS","android.permission.INSTALL_PACKAGES","android.permission.INTERACT_ACROSS_USERS_FULL","android.permission.DUMP","android.permission.MANAGE_USERS_FAKE"})require(!gate(ok,0,method,p,VALID),"no other permission adapted");
        for(int i=0;i<VALID.length;i++){List<StackTraceElement> f=new ArrayList<>(Arrays.asList(VALID));f.remove(i);require(!gate(ok,0,method,perm,f.toArray(new StackTraceElement[0])),"missing real call frame must delegate");StackTraceElement[] spoof=VALID.clone();spoof[i]=frame("com.example.Foreign",VALID[i].getMethodName());require(!gate(ok,0,method,perm,spoof),"lookalike method from another class must delegate");}
        for(String operation:new String[]{"createUser","createUserInternal","removeUser","removeUserEvenWhenDisallowed","setUserName","setUserRestriction","grantAdmin"}){List<StackTraceElement> f=new ArrayList<>(Arrays.asList(VALID));f.add(frame("com.android.server.pm.UserManagerService",operation));require(!gate(ok,0,method,perm,f.toArray(new StackTraceElement[0])),"user mutation must never use read-only policy");}
        require(!gate(ok,0,method,perm,new StackTraceElement[0]),"empty stack rejected");
        StackTraceElement[] overlay={frame("com.android.server.pm.UserManagerService","getUsers"),frame("com.android.server.om.OverlayManagerService","initIfNeeded"),frame("com.android.server.SystemServer","startBootstrapServices"),frame("android.app.ActivityManager","checkComponentPermission")};
        boolean[] published={true,true,true,true,false};require(gate(published,0,method,perm,overlay),"original OMS bootstrap read allowed after PMS published");
        require(!gate(published,0,method,perm,VALID),"Settings constructor exception expires after publish");
        for(int n=0;n<4;n++){boolean[] wrong=published.clone();wrong[n]=false;require(!gate(wrong,0,method,perm,overlay),"OMS still requires actual main thread/PID/UID/target UID");}
        for(int n=0;n<overlay.length;n++){List<StackTraceElement> missing=new ArrayList<>(Arrays.asList(overlay));missing.remove(n);require(!gate(published,0,method,perm,missing.toArray(new StackTraceElement[0])),"OMS public reads missing original bootstrap frame denied");}
        StackTraceElement[] async={frame("com.android.server.pm.UserManagerService","getUsers"),frame("com.android.server.pm.Settings","getUsers"),frame("com.android.server.pm.PackageManagerService","writeSettings"),frame("com.android.server.pm.PackageHandler","doHandleMessage"),frame("android.app.ActivityManager","checkComponentPermission")};
        require(KealBootstrap.SettingsSelfReadGate.permits(false,true,true,true,true,false,0,method,perm,async),"actual original PM handler read-only Settings persistence recognized");
        require(!KealBootstrap.SettingsSelfReadGate.permits(false,false,true,true,true,false,0,method,perm,async),"foreign thread cannot borrow PackageHandler-looking stack");
        for(int n=0;n<async.length;n++){List<StackTraceElement> missing=new ArrayList<>(Arrays.asList(async));missing.remove(n);require(!KealBootstrap.SettingsSelfReadGate.permits(false,true,true,true,true,false,0,method,perm,missing.toArray(new StackTraceElement[0])),"missing original async persistence frame rejected");}
        System.out.println("PASS: "+checks+" Settings internal self-read policy checks; cross-thread/PID/UID/device/published-service and user mutation paths delegate; no stored package grant");
    }
}
