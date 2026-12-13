package keal.vm.guest;
import java.util.*;
public final class RoleControllerReadPolicyTest {
    static int checks;
    static StackTraceElement f(String c,String m){return new StackTraceElement(c,m,"Original.java",1);}
    static final StackTraceElement[] VALID={
        f("android.app.ApplicationPackageManager","getPermissionControllerPackageName"),
        f("android.app.role.RoleControllerManager","getRemoteServiceComponentName"),
        f("android.app.role.RoleControllerManager","initializeRemoteServiceComponentName"),
        f("com.android.role.RoleService","<init>"),
        f("com.android.server.SystemServiceManager","startService"),
        f("com.android.server.SystemServer","startOtherServices")
    };
    static boolean gate(boolean main,boolean pid,boolean uid,boolean owner,String method,int argc,StackTraceElement[] frames){
        return KealBootstrap.RoleControllerReadGate.permits(main,pid,uid,owner,method,argc,frames);
    }
    static void require(boolean value,String message){checks++;if(!value)throw new AssertionError(message);}
    public static void main(String[] args){
        require(gate(true,true,true,true,"getPermissionControllerPackageName",0,VALID),"exact RoleService constructor stack permitted");
        for(int i=0;i<VALID.length;i++){
            List<StackTraceElement> missing=new ArrayList<>(Arrays.asList(VALID));missing.remove(i);
            require(!gate(true,true,true,true,"getPermissionControllerPackageName",0,missing.toArray(new StackTraceElement[0])),"each original stack frame is required");
            StackTraceElement[] foreign=VALID.clone();foreign[i]=f("com.example.Foreign",VALID[i].getMethodName());
            require(!gate(true,true,true,true,"getPermissionControllerPackageName",0,foreign),"lookalike frame rejected");
        }
        require(!gate(false,true,true,true,"getPermissionControllerPackageName",0,VALID),"main thread required");
        require(!gate(true,false,true,true,"getPermissionControllerPackageName",0,VALID),"self pid required");
        require(!gate(true,true,false,true,"getPermissionControllerPackageName",0,VALID),"self uid required");
        require(!gate(true,true,true,false,"getPermissionControllerPackageName",0,VALID),"original package manager owner required");
        require(!gate(true,true,true,true,"getPackageInfo",0,VALID),"exact getter required");
        require(!gate(true,true,true,true,"getPermissionControllerPackageName",1,VALID),"zero arguments required");
        require(!gate(true,true,true,true,"getPermissionControllerPackageName",0,null),"non-null stack required");
        System.out.println("PASS: "+checks+" original RoleController getter policy checks; exact constructor stack and owner required; public queries unchanged");
    }
}
