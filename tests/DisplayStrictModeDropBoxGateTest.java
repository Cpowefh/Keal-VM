package keal.vm.guest;

import java.util.*;

/** Unit fixture for the display-thread StrictMode DropBox tag-read gate.
 * Production gate only; no device, no provider, no desktop. */
public final class DisplayStrictModeDropBoxGateTest {
    private static int cases;
    private static final String[] STACK={
        "android.app.AppOpsManager#checkPackage",
        "android.content.ContentProvider#getCallingAttributionSource",
        "android.content.ContentProvider#getCallingPackage",
        "com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow",
        "com.android.providers.settings.SettingsProvider#enforceSettingReadable",
        "com.android.providers.settings.SettingsProvider#getGlobalSetting",
        "com.android.providers.settings.SettingsProvider#call",
        "android.content.ContentProvider#call",
        "android.content.ContentProvider$Transport#call",
        "android.provider.Settings$NameValueCache#getStringForUser",
        "android.provider.Settings$Global#getStringForUser",
        "android.provider.Settings$Global#getString",
        "com.android.server.DropBoxManagerService#isTagEnabled",
        "com.android.server.DropBoxManagerService$2#isTagEnabled",
        "android.os.DropBoxManager#isTagEnabled",
        "com.android.server.am.ActivityManagerService#logStrictModeViolationToDropBox",
        "com.android.server.am.ActivityManagerService#handleApplicationStrictModeViolation",
        "android.os.StrictMode#handleApplicationStrictModeViolation",
        "android.os.StrictMode$AndroidBlockGuardPolicy#onThreadPolicyViolation",
        "android.os.Handler#handleCallback",
        "android.os.Handler#dispatchMessage",
        "android.os.Looper#loopOnce",
        "android.os.Looper#loop",
        "android.os.HandlerThread#run",
        "com.android.server.ServiceThread#run"};
    private static StackTraceElement[] frames(String[] items){
        StackTraceElement[] out=new StackTraceElement[items.length];
        for(int i=0;i<items.length;i++){
            int at=items[i].indexOf('#');
            out[i]=new StackTraceElement(items[i].substring(0,at),items[i].substring(at+1),null,i+1);
        }
        return out;
    }
    private static void check(boolean value,String name){
        cases++;
        if(!value){System.err.println("FAIL case="+cases+" "+name);System.exit(1);}
    }
    private static boolean permits(boolean thread,boolean pid,boolean uid,boolean owner,int actual,int query,String method,String pkg,String[] items){
        return KealBootstrap.DisplayStrictModeDropBoxGate.permits(thread,pid,uid,owner,actual,query,method,pkg,frames(items));
    }
    private static boolean ok(String[] items){return permits(true,true,true,true,10291,10291,"checkPackage","android",items);}
    private static String[] clone(String[] src){return src.clone();}

    public static void main(String[] a){
        check(ok(STACK),"exact observed display StrictMode DropBox stack");
        check(!permits(false,true,true,true,10291,10291,"checkPackage","android",STACK),"not the real DisplayThread");
        check(!permits(true,false,true,true,10291,10291,"checkPackage","android",STACK),"foreign pid");
        check(!permits(true,true,false,true,10291,10291,"checkPackage","android",STACK),"foreign uid");
        check(!permits(true,true,true,false,10291,10291,"checkPackage","android",STACK),"owner replaced");
        check(!permits(true,true,true,true,10291,10300,"checkPackage","android",STACK),"query uid mismatch");
        check(!permits(true,true,true,true,0,0,"checkPackage","android",STACK),"zero uid");
        check(!permits(true,true,true,true,10291,10291,"noteOp","android",STACK),"wrong AppOps method");
        check(!permits(true,true,true,true,10291,10291,"checkPackage","com.other",STACK),"wrong package");
        check(!KealBootstrap.DisplayStrictModeDropBoxGate.permits(true,true,true,true,10291,10291,"checkPackage","android",null),"null stack");

        // A non-StrictMode DropBox tag read must not match this gate.
        String[] noStrict=clone(STACK);
        noStrict[17]="android.os.Handler#handleCallback";
        check(!ok(noStrict),"missing StrictMode reporter refused");
        String[] noBlockGuard=clone(STACK);
        noBlockGuard[18]="android.os.Handler#handleCallback";
        check(!ok(noBlockGuard),"missing BlockGuardPolicy refused");
        // The addErrorToDropBox shape is a different gate, not this one.
        String[] errorBox=clone(STACK);
        errorBox[15]="com.android.server.am.ActivityManagerService#addErrorToDropBox";
        check(!ok(errorBox),"addErrorToDropBox shape refused");

        // Writes are refused even when the read shape matches.
        for(String write:new String[]{"putStringForUser","setGlobalSetting","delete","reset","insert","update","mutateGlobalSetting"}){
            String[] items=clone(STACK);items[5]="com.android.providers.settings.SettingsProvider#"+write;
            check(!ok(items),"write refused via provider "+write);
            String[] s2=clone(STACK);s2[11]="android.provider.Settings$Global#"+write;
            check(!ok(s2),"write refused via Settings.Global "+write);
        }
        // Order and completeness are required.
        List<String> reversed=new ArrayList<>(Arrays.asList(STACK));
        Collections.reverse(reversed);
        check(!ok(reversed.toArray(new String[0])),"reversed stack refused");
        for(int i=0;i<STACK.length;i++){
            List<String> missing=new ArrayList<>(Arrays.asList(STACK));
            missing.remove(i);
            check(!ok(missing.toArray(new String[0])),"missing frame "+i+" refused");
        }
        // The bottom of the stack must be the real ServiceThread loop.
        check(!ok(Arrays.copyOf(STACK,STACK.length-1)),"missing bottom ServiceThread#run refused");
        String[] wrongBottom=clone(STACK);
        wrongBottom[STACK.length-1]="com.android.server.SomeOtherThread#run";
        check(!ok(wrongBottom),"foreign bottom frame refused");
        // A deeper stack below ServiceThread#run is not the observed one.
        String[] deeper=new String[STACK.length+1];
        System.arraycopy(STACK,0,deeper,0,STACK.length);
        deeper[STACK.length]="java.lang.Thread#run";
        check(!ok(deeper),"deeper stack below ServiceThread refused");
        System.out.println("DISPLAY_STRICTMODE_DROPBOX_GATE_OK cases="+cases+" exact_observed_stack=yes writes_refused=yes ordered_stack_required=yes real_thread_identity_required=yes desktop_verified=no");
    }
}
