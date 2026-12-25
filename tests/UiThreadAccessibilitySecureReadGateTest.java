package keal.vm.guest;
import java.util.*;
/** Exact-stack test for the observed android.ui thread read of
 * Settings.Secure "user_setup_complete" while PhoneWindowManager initializes
 * AccessibilityShortcutController during SystemServer.startOtherServices. */
public final class UiThreadAccessibilitySecureReadGateTest {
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
    private static final String[] TAIL_BOTTOM={
        "com.android.server.policy.PhoneWindowManager$Injector#getAccessibilityShortcutController",
        "com.android.server.policy.PhoneWindowManager#init",
        "com.android.server.policy.PhoneWindowManager#init",
        "com.android.server.wm.WindowManagerService$5#run",
        "android.os.Handler$BlockingRunnable#run",
        "android.os.Handler#handleCallback",
        "android.os.Handler#dispatchMessage",
        "android.os.Looper#loopOnce",
        "android.os.Looper#loop",
        "android.os.HandlerThread#run",
        "com.android.server.ServiceThread#run",
        "com.android.server.UiThread#run"};
    private static final String[] VAR_SETUP={
        "android.provider.Settings$Secure#getStringForUser",
        "android.provider.Settings$Secure#getIntForUser",
        "com.android.internal.accessibility.AccessibilityShortcutController$UserSetupCompleteObserver#isUserSetupComplete",
        "com.android.internal.accessibility.AccessibilityShortcutController$UserSetupCompleteObserver#<init>",
        "com.android.internal.accessibility.AccessibilityShortcutController#<init>"};
    private static final String[] VAR_TARGET={
        "android.provider.Settings$Secure#getStringForUser",
        "com.android.internal.accessibility.AccessibilityShortcutController#hasShortcutTarget",
        "com.android.internal.accessibility.AccessibilityShortcutController#onSettingsChanged",
        "com.android.internal.accessibility.AccessibilityShortcutController#setCurrentUser",
        "com.android.internal.accessibility.AccessibilityShortcutController#<init>"};
    private static final String[] VAR_DIALOG={
        "android.provider.Settings$Secure#getStringForUser",
        "android.provider.Settings$Secure#getIntForUser",
        "com.android.internal.accessibility.AccessibilityShortcutController#onSettingsChanged",
        "com.android.internal.accessibility.AccessibilityShortcutController#setCurrentUser",
        "com.android.internal.accessibility.AccessibilityShortcutController#<init>"};
    private static String[] stack(String[] variant){
        String[] out=new String[PREFIX.length+variant.length+TAIL_BOTTOM.length];
        int at=0;
        System.arraycopy(PREFIX,0,out,at,PREFIX.length);at+=PREFIX.length;
        System.arraycopy(variant,0,out,at,variant.length);at+=variant.length;
        System.arraycopy(TAIL_BOTTOM,0,out,at,TAIL_BOTTOM.length);
        return out;
    }
    private static String[] stack(){return stack(VAR_SETUP);}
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
    private static boolean gate(boolean ui,boolean pid,boolean uid,boolean owner,int actual,int query,String method,String pkg,String[] items){
        return KealBootstrap.UiThreadAccessibilitySetupSecureReadGate.permits(ui,pid,uid,owner,actual,query,method,pkg,items==null?null:frames(items));
    }
    private static boolean ok(String[] items){return gate(true,true,true,true,10291,10291,"checkPackage","android",items);}

    public static void main(String[] a){
        check(ok(stack(VAR_SETUP)),"exact observed UiThread accessibility user_setup_complete read");
        check(ok(stack(VAR_TARGET)),"exact observed UiThread hasShortcutTarget string read");
        check(ok(stack(VAR_DIALOG)),"exact observed UiThread onSettingsChanged int read");
        // A stack that is neither variant (missing setCurrentUser) is refused.
        String[] noSetUser=stack(VAR_DIALOG);
        noSetUser[PREFIX.length+3]="com.android.internal.accessibility.AccessibilityShortcutController#<init>";
        check(!ok(noSetUser),"onSettingsChanged without setCurrentUser refused");
        check(!gate(false,true,true,true,10291,10291,"checkPackage","android",stack()),"not the real android.ui thread");
        check(!gate(true,false,true,true,10291,10291,"checkPackage","android",stack()),"foreign pid");
        check(!gate(true,true,false,true,10291,10291,"checkPackage","android",stack()),"foreign uid");
        check(!gate(true,true,true,false,10291,10291,"checkPackage","android",stack()),"owner replaced");
        check(!gate(true,true,true,true,10291,10300,"checkPackage","android",stack()),"query uid mismatch");
        check(!gate(true,true,true,true,0,0,"checkPackage","android",stack()),"zero uid");
        check(!gate(true,true,true,true,10291,10291,"noteOp","android",stack()),"wrong AppOps method");
        check(!gate(true,true,true,true,10291,10291,"checkPackage","com.other",stack()),"wrong package");
        check(!gate(true,true,true,true,10291,10291,"checkPackage","android",null),"null stack");

        // A display thread running the same code is NOT this observed path.
        check(!gate(false,true,true,true,10291,10291,"checkPackage","android",stack()),"display thread refused");
        // Both PhoneWindowManager.init frames are required.
        List<String> oneInit=new ArrayList<>(Arrays.asList(stack(VAR_SETUP)));
        oneInit.remove(PREFIX.length+5+1);
        check(!ok(oneInit.toArray(new String[0])),"single PhoneWindowManager.init refused");
        // The WindowManagerService runnable identity is pinned.
        String[] otherRunnable=stack(VAR_SETUP);
        otherRunnable[PREFIX.length+VAR_SETUP.length+1]="com.android.server.wm.WindowManagerService$6#run";
        check(!ok(otherRunnable),"different WindowManagerService runnable refused");
        // A different accessibility observer is not this path.
        String[] otherObserver=stack(VAR_SETUP);
        otherObserver[PREFIX.length+2]="com.android.internal.accessibility.OtherObserver#isUserSetupComplete";
        check(!ok(otherObserver),"different accessibility observer refused");
        // Non-UiThread bottom frame refused.
        String[] otherBottom=stack();
        otherBottom[otherBottom.length-1]="com.android.server.DisplayThread#run";
        check(!ok(otherBottom),"different bottom thread refused");
        // Different Secure getter refused.
        String[] floatGetter=stack(VAR_SETUP);
        floatGetter[PREFIX.length+1]="android.provider.Settings$Secure#getFloatForUser";
        check(!ok(floatGetter),"different Secure getter refused");
        // Writes refused.
        for(String write:new String[]{"putString","putIntForUser","insert","deleteSetting","setSetting"}){
            String[] items=stack(VAR_SETUP);items[5]="com.android.providers.settings.SettingsProvider#"+write;
            check(!ok(items),"write refused via provider "+write);
        }
        String[] secureWrite=stack(VAR_SETUP);
        secureWrite[PREFIX.length]="android.provider.Settings$Secure#putStringForUser";
        check(!ok(secureWrite),"Secure write frame refused");
        // Order and completeness.
        for(String[] variant:new String[][]{VAR_SETUP,VAR_TARGET,VAR_DIALOG}){
            List<String> reversed=new ArrayList<>(Arrays.asList(stack(variant)));
            Collections.reverse(reversed);
            check(!ok(reversed.toArray(new String[0])),"reversed stack refused");
            for(int i=0;i<stack(variant).length;i++){
                List<String> missing=new ArrayList<>(Arrays.asList(stack(variant)));
                missing.remove(i);
                check(!ok(missing.toArray(new String[0])),"missing frame "+i+" refused");
            }
        }
        System.out.println("UI_THREAD_ACCESSIBILITY_SECURE_READ_GATE_OK cases="+cases+" exact_observed_stack=yes reads_covered=3 writes_refused=yes ordered_stack_required=yes real_ui_thread_required=yes desktop_verified=no");
    }
}
