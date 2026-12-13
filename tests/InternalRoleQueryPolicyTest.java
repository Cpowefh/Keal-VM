package keal.vm.guest;
import java.util.*;
public final class InternalRoleQueryPolicyTest {
    static int checks;
    static StackTraceElement frame(String cls,String method){return new StackTraceElement(cls,method,"Original.java",1);}
    static StackTraceElement[] frames(String role){return new StackTraceElement[]{frame("com.android.server.pm.ComputerEngine","queryIntentActivitiesInternal"),frame("com.android.server.pm.PackageManagerService",role),frame("com.android.server.pm.PackageManagerService","<init>")};}
    static String gate(boolean[] flags,int user,StackTraceElement[] frames){return KealBootstrap.InternalRoleQueryGate.role(flags[0],flags[1],flags[2],flags[3],flags[4],flags[5],user,frames);}
    static void require(boolean value,String why){checks++;if(!value)throw new AssertionError(why);}
    public static void main(String[] args){
        String[] names={"getRequiredInstallerLPr","getRequiredUninstallerLPr","getRequiredPermissionControllerLPr","getStorageManagerPackageName","getSetupWizardPackageNameImpl"};
        String[] roles={"installer","uninstaller","permission-controller","storage-manager","setup-wizard"};
        boolean[] valid={true,true,true,true,true,true};
        for(int i=0;i<names.length;i++){
            StackTraceElement[] f=frames(names[i]);require(roles[i].equals(gate(valid,0,f)),"actual original role recognized");
            for(int mask=0;mask<63;mask++){boolean[] conditions=new boolean[6];for(int n=0;n<6;n++)conditions[n]=(mask&(1<<n))!=0;require(gate(conditions,0,f)==null,"non-main/foreign caller/published service/different snapshot/wrong UID/existing setting must delegate");}
            for(int user:new int[]{-1,1,10,1000})require(gate(valid,user,f)==null,"nonzero user must delegate");
            for(int skip=0;skip<f.length;skip++){ArrayList<StackTraceElement> shorter=new ArrayList<>(Arrays.asList(f));shorter.remove(skip);require(gate(valid,0,shorter.toArray(new StackTraceElement[0]))==null,"missing original constructor/query/role must delegate");}
        }
        for(String other:new String[]{"queryIntentActivities","resolveIntent","installPackage","getRequiredInstallerLPr$fake","<init>"})require(gate(valid,0,frames(other))==null,"unapproved caller must delegate");
        StackTraceElement[] fake=frames("getRequiredInstallerLPr");fake[1]=frame("com.example.Untrusted","getRequiredInstallerLPr");require(gate(valid,0,fake)==null,"lookalike method in another class must delegate");
        require(gate(valid,0,new StackTraceElement[0])==null,"empty stack must delegate");
        System.out.println("PASS: "+checks+" internal-role policy checks; all non-constructor/nonself/public/published/foreign-user paths delegate; no UID or permission grants");
    }
}
