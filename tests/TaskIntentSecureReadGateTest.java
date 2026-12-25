package keal.vm.guest;
import java.util.*;
/** Exact-stack test for the observed Task.setIntent read of
 * Settings.Secure "user_setup_complete" during SystemServer.startOtherServices. */
public final class TaskIntentSecureReadGateTest {
    private static int cases;
    private static final String[] PREFIX={
        "android.app.AppOpsManager#checkPackage",
        "android.content.ContentProvider#getCallingAttributionSource",
        "android.content.ContentProvider#getCallingPackage",
        "com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow",
        "com.android.providers.settings.SettingsProvider#enforceSettingReadable",
        "com.android.providers.settings.SettingsProvider#getSecureSetting",
        "com.android.providers.settings.SettingsProvider#call",
        "android.content.ContentProvider#call",
        "android.content.ContentProvider$Transport#call",
        "android.provider.Settings$NameValueCache#getStringForUser"};
    private static final String[] TAIL={
        "android.provider.Settings$Secure#getStringForUser",
        "android.provider.Settings$Secure#getIntForUser",
        "com.android.server.wm.Task#setIntent",
        "com.android.server.wm.Task#<init>",
        "com.android.server.wm.Task#<init>",
        "com.android.server.wm.Task$Builder#buildInner",
        "com.android.server.wm.Task$Builder#build",
        "com.android.server.wm.TaskDisplayArea#createRootTask",
        "com.android.server.wm.TaskDisplayArea#createRootTask",
        "com.android.server.wm.TaskDisplayArea#getOrCreateRootHomeTask",
        "com.android.server.wm.RootWindowContainer#setWindowManager",
        "com.android.server.wm.ActivityTaskManagerService#setWindowManager",
        "com.android.server.am.ActivityManagerService#setWindowManager",
        "com.android.server.SystemServer#startOtherServices",
        "com.android.server.SystemServer#run",
        "com.android.server.SystemServer#main",
        "java.lang.reflect.Method#invoke",
        "keal.vm.guest.KealBootstrap#main",
        "com.android.internal.os.RuntimeInit#nativeFinishInit",
        "com.android.internal.os.RuntimeInit#main"};
    private static String[] stack(){
        String[] out=new String[PREFIX.length+TAIL.length];
        System.arraycopy(PREFIX,0,out,0,PREFIX.length);
        System.arraycopy(TAIL,0,out,PREFIX.length,TAIL.length);
        return out;
    }
    private static StackTraceElement[] frames(String[] items){
        StackTraceElement[] out=new StackTraceElement[items.length];
        for(int i=0;i<items.length;i++){int at=items[i].indexOf('#');
            out[i]=new StackTraceElement(items[i].substring(0,at),items[i].substring(at+1),null,i+1);}
        return out;
    }
    private static void check(boolean value,String name){
        cases++;
        if(!value){System.err.println("FAIL case="+cases+" "+name);System.exit(1);}
    }
    private static boolean gate(boolean main,boolean pid,boolean uid,boolean owner,int actual,int query,String method,String pkg,String[] items){
        return KealBootstrap.TaskIntentSecureReadGate.permits(main,pid,uid,owner,actual,query,method,pkg,items==null?null:frames(items));
    }
    private static boolean ok(String[] items){return gate(true,true,true,true,10291,10291,"checkPackage","android",items);}

    public static void main(String[] a){
        check(ok(stack()),"exact observed Task.setIntent user_setup_complete read");
        check(!gate(false,true,true,true,10291,10291,"checkPackage","android",stack()),"not system_server main thread");
        check(!gate(true,false,true,true,10291,10291,"checkPackage","android",stack()),"foreign pid");
        check(!gate(true,true,false,true,10291,10291,"checkPackage","android",stack()),"foreign uid");
        check(!gate(true,true,true,false,10291,10291,"checkPackage","android",stack()),"owner replaced");
        check(!gate(true,true,true,true,10291,10300,"checkPackage","android",stack()),"query uid mismatch");
        check(!gate(true,true,true,true,0,0,"checkPackage","android",stack()),"zero uid");
        check(!gate(true,true,true,true,10291,10291,"noteOp","android",stack()),"wrong AppOps method");
        check(!gate(true,true,true,true,10291,10291,"checkPackage","com.other",stack()),"wrong package");
        check(!gate(true,true,true,true,10291,10291,"checkPackage","android",null),"null stack");

        // A single Task.<init> / single createRootTask frame is not the observed stack.
        List<String> oneInit=new ArrayList<>(Arrays.asList(stack()));
        oneInit.remove(PREFIX.length+4);
        check(!ok(oneInit.toArray(new String[0])),"single Task init frame refused");
        List<String> oneRoot=new ArrayList<>(Arrays.asList(stack()));
        oneRoot.remove(PREFIX.length+8);
        check(!ok(oneRoot.toArray(new String[0])),"single createRootTask frame refused");

        // Different builder path or a non-home root task caller is refused.
        String[] otherBuilder=stack();
        otherBuilder[PREFIX.length+5]="com.android.server.wm.Task$Builder#build";
        check(!ok(otherBuilder),"different builder path refused");
        String[] otherCaller=stack();
        otherCaller[PREFIX.length+9]="com.android.server.wm.TaskDisplayArea#createRootTaskForApp";
        check(!ok(otherCaller),"different root task caller refused");
        String[] otherRoot=stack();
        otherRoot[otherRoot.length-12]="com.android.server.wm.RootWindowContainer#startActivity";
        check(!ok(otherRoot),"different RootWindowContainer caller refused");

        // Writes and other getters are refused.
        String[] floatGetter=stack();
        floatGetter[PREFIX.length+1]="android.provider.Settings$Secure#getFloatForUser";
        check(!ok(floatGetter),"different Secure getter refused");
        for(String write:new String[]{"putString","putIntForUser","insert","deleteSetting","setSetting"}){
            String[] items=stack();items[5]="com.android.providers.settings.SettingsProvider#"+write;
            check(!ok(items),"write refused via provider "+write);
        }
        String[] secureWrite=stack();
        secureWrite[PREFIX.length]="android.provider.Settings$Secure#putStringForUser";
        check(!ok(secureWrite),"Secure write frame refused");

        // Order and completeness required.
        List<String> reversed=new ArrayList<>(Arrays.asList(stack()));
        Collections.reverse(reversed);
        check(!ok(reversed.toArray(new String[0])),"reversed stack refused");
        for(int i=0;i<stack().length;i++){
            List<String> missing=new ArrayList<>(Arrays.asList(stack()));
            missing.remove(i);
            check(!ok(missing.toArray(new String[0])),"missing frame "+i+" refused");
        }
        System.out.println("TASK_INTENT_SECURE_READ_GATE_OK cases="+cases+" exact_observed_stack=yes writes_refused=yes ordered_stack_required=yes main_thread_required=yes desktop_verified=no");
    }
}
