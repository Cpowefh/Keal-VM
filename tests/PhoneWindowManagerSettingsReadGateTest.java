package keal.vm.guest;
import java.util.*;
/** Exact-stack test for the observed android.ui thread reads performed by the
 * original PhoneWindowManager.updateSettings(Handler) during
 * WindowManagerService construction. All 22 read sites were verified in the
 * dexdump of services.jar classes2.dex (3ed83c..3edbd8); none of the keys is
 * in any Settings$System / Settings$Secure / Settings$Global MOVED_TO_* set,
 * so each read stays in its own provider namespace. */
public final class PhoneWindowManagerSettingsReadGateTest {
    private static int cases;
    private static final String[] TAIL={
        "com.android.server.policy.PhoneWindowManager#updateSettings",
        "com.android.server.policy.PhoneWindowManager#updateSettings",
        "com.android.server.policy.PhoneWindowManager#-$$Nest$mupdateSettings",
        "com.android.server.policy.PhoneWindowManager$SettingsObserver#observe",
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
    private static final String[] SYSTEM_CHAIN={
        "android.provider.Settings$System#getStringForUser",
        "android.provider.Settings$System#getIntForUser"};
    private static final String[] SECURE_INT_CHAIN={
        "android.provider.Settings$Secure#getStringForUser",
        "android.provider.Settings$Secure#getIntForUser"};
    private static final String[] SECURE_STR_CHAIN={
        "android.provider.Settings$Secure#getStringForUser"};
    private static final String[] GLOBAL_INT_CHAIN={
        "android.provider.Settings$Global#getStringForUser",
        "android.provider.Settings$Global#getString",
        "android.provider.Settings$Global#getInt"};
    private static final String[] GLOBAL_LONG_CHAIN={
        "android.provider.Settings$Global#getStringForUser",
        "android.provider.Settings$Global#getString",
        "android.provider.Settings$Global#getLong"};
    /** boot23 observed: updateSettings:3004 -> updateWakeGestureListenerLp
     * -> shouldEnableWakeGestureLp:3143 -> getLidBehavior:1387 reads
     * Settings.Global "lid_behavior" through Global.getInt. */
    private static final String[] LID_BEHAVIOR_CHAIN={
        "android.provider.Settings$Global#getStringForUser",
        "android.provider.Settings$Global#getString",
        "android.provider.Settings$Global#getInt",
        "com.android.server.policy.PhoneWindowManager#getLidBehavior",
        "com.android.server.policy.PhoneWindowManager#shouldEnableWakeGestureLp",
        "com.android.server.policy.PhoneWindowManager#updateWakeGestureListenerLp"};
    private static final String[][] CHAINS={SYSTEM_CHAIN,SECURE_INT_CHAIN,SECURE_STR_CHAIN,GLOBAL_INT_CHAIN,GLOBAL_LONG_CHAIN,LID_BEHAVIOR_CHAIN};
    private static String[] stack(String branch,String[] chain){
        String[] items={
            "android.app.AppOpsManager#checkPackage",
            "android.content.ContentProvider#getCallingAttributionSource",
            "android.content.ContentProvider#getCallingPackage",
            "com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow",
            "com.android.providers.settings.SettingsProvider#enforceSettingReadable",
            "com.android.providers.settings.SettingsProvider#"+branch,
            "com.android.providers.settings.SettingsProvider#call",
            "android.content.ContentProvider#call",
            "android.content.ContentProvider$Transport#call",
            "android.provider.Settings$NameValueCache#getStringForUser"};
        String[] out=new String[items.length+chain.length+TAIL.length];
        int at=0;
        System.arraycopy(items,0,out,at,items.length);at+=items.length;
        System.arraycopy(chain,0,out,at,chain.length);at+=chain.length;
        System.arraycopy(TAIL,0,out,at,TAIL.length);
        return out;
    }
    private static String branchFor(String[] chain){
        if(chain[0].startsWith("android.provider.Settings$System#"))return "getSystemSetting";
        if(chain[0].startsWith("android.provider.Settings$Global#"))return "getGlobalSetting";
        return "getSecureSetting";
    }
    private static String[] stack(String[] chain){return stack(branchFor(chain),chain);}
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
        return KealBootstrap.PhoneWindowManagerSettingsReadGate.permits(ui,pid,uid,owner,actual,query,method,pkg,items==null?null:frames(items));
    }
    private static boolean ok(String[] items){return gate(true,true,true,true,10291,10291,"checkPackage","android",items);}

    public static void main(String[] a){
        // All five observed chains are accepted.
        check(ok(stack(SYSTEM_CHAIN)),"exact System end_button_behavior/screen_off_timeout chain");
        check(ok(stack(SECURE_INT_CHAIN)),"exact Secure int-for-user chain");
        check(ok(stack(SECURE_STR_CHAIN)),"exact Secure string-for-user chain");
        check(ok(stack(GLOBAL_INT_CHAIN)),"exact Global getInt chain");
        check(ok(stack(GLOBAL_LONG_CHAIN)),"exact Global getLong chain");
        check(ok(stack(LID_BEHAVIOR_CHAIN)),"exact boot23 getLidBehavior lid_behavior chain");
        // Each chain is pinned to its own namespace provider branch.
        check(!ok(stack("getGlobalSetting",SYSTEM_CHAIN)),"System chain with Global provider branch refused");
        check(!ok(stack("getSecureSetting",SYSTEM_CHAIN)),"System chain with Secure provider branch refused");
        check(!ok(stack("getSystemSetting",SECURE_INT_CHAIN)),"Secure chain with System provider branch refused");
        check(!ok(stack("getGlobalSetting",SECURE_INT_CHAIN)),"Secure chain with Global provider branch refused");
        check(!ok(stack("getSystemSetting",GLOBAL_INT_CHAIN)),"Global chain with System provider branch refused");
        check(!ok(stack("getSecureSetting",GLOBAL_INT_CHAIN)),"Global chain with Secure provider branch refused");
        check(!ok(stack("getSecureSetting",GLOBAL_LONG_CHAIN)),"Global getLong chain with Secure provider branch refused");
        check(!ok(stack("getSecureSetting",LID_BEHAVIOR_CHAIN)),"lid_behavior chain with Secure provider branch refused");
        check(!ok(stack("getSystemSetting",LID_BEHAVIOR_CHAIN)),"lid_behavior chain with System provider branch refused");
        // The chain order is exact: dropping the intermediate string frame breaks it.
        String[] noGlobalString=stack(GLOBAL_INT_CHAIN);
        noGlobalString[10+1]="android.provider.Settings$Global#getLong";
        check(!ok(noGlobalString),"Global getInt without getString frame refused");
        String[] noSecureString=stack(SECURE_INT_CHAIN);
        noSecureString[10]="android.provider.Settings$Secure#getIntForUser";
        check(!ok(noSecureString),"Secure getIntForUser without getStringForUser refused");
        String[] noSystemString=stack(SYSTEM_CHAIN);
        noSystemString[10]="android.provider.Settings$System#getIntForUser";
        check(!ok(noSystemString),"System getIntForUser without getStringForUser refused");
        // Wrong getter combinations.
        String[] globalFloat=stack(GLOBAL_INT_CHAIN);
        globalFloat[12]="android.provider.Settings$Global#getFloat";
        check(!ok(globalFloat),"Global getFloat refused");
        String[] secureFloat=stack(SECURE_STR_CHAIN);
        secureFloat[10]="android.provider.Settings$Secure#getFloatForUser";
        check(!ok(secureFloat),"Secure getFloatForUser refused");
        // Thread and caller identity.
        check(!gate(false,true,true,true,10291,10291,"checkPackage","android",stack(SYSTEM_CHAIN)),"not the real android.ui thread");
        check(!gate(true,false,true,true,10291,10291,"checkPackage","android",stack(SYSTEM_CHAIN)),"foreign pid");
        check(!gate(true,true,false,true,10291,10291,"checkPackage","android",stack(SYSTEM_CHAIN)),"foreign uid");
        check(!gate(true,true,true,false,10291,10291,"checkPackage","android",stack(SYSTEM_CHAIN)),"owner replaced");
        check(!gate(true,true,true,true,10291,10300,"checkPackage","android",stack(SYSTEM_CHAIN)),"query uid mismatch");
        check(!gate(true,true,true,true,10291,10291,"noteOp","android",stack(SYSTEM_CHAIN)),"wrong AppOps method");
        check(!gate(true,true,true,true,10291,10291,"checkPackage","com.other",stack(SYSTEM_CHAIN)),"wrong package");
        check(!gate(true,true,true,true,10291,10291,"checkPackage","android",null),"null stack");
        // The observed tail is pinned: both updateSettings frames, the nest entry,
        // SettingsObserver.observe, both init frames, the WMS runnable and UiThread.
        String[] noSecondUpdate=stack(SYSTEM_CHAIN);
        noSecondUpdate[10+SYSTEM_CHAIN.length+1]="com.android.server.policy.PhoneWindowManager#foo";
        check(!ok(noSecondUpdate),"single updateSettings frame refused");
        String[] noNest=stack(SYSTEM_CHAIN);
        noNest[10+SYSTEM_CHAIN.length+2]="com.android.server.policy.PhoneWindowManager#updateSettings";
        check(!ok(noNest),"missing nested updateSettings entry refused");
        String[] noObserve=stack(SYSTEM_CHAIN);
        noObserve[10+SYSTEM_CHAIN.length+3]="com.android.server.policy.PhoneWindowManager$SettingsObserver#update";
        check(!ok(noObserve),"different SettingsObserver method refused");
        String[] otherRunnable=stack(SYSTEM_CHAIN);
        otherRunnable[10+SYSTEM_CHAIN.length+6]="com.android.server.policy.PhoneWindowManager$$ExternalSyntheticLambda0#run";
        check(!ok(otherRunnable),"different WMS runnable refused");
        String[] otherBottom=stack(SYSTEM_CHAIN);
        otherBottom[otherBottom.length-1]="com.android.server.DisplayThread#run";
        check(!ok(otherBottom),"different bottom thread refused");
        String[] truncated=stack(SYSTEM_CHAIN);
        check(!ok(Arrays.copyOf(truncated,truncated.length-1)),"truncated UiThread tail refused");
        String[] missingInit=stack(SYSTEM_CHAIN);
        missingInit[10+SYSTEM_CHAIN.length+5]="com.android.server.policy.PhoneWindowManager#initLw";
        check(!ok(missingInit),"single PhoneWindowManager.init refused");
        // Provider head is pinned.
        String[] noEnforce=stack(SYSTEM_CHAIN);
        noEnforce[4]="com.android.providers.settings.SettingsProvider#enforceNonRestricted";
        check(!ok(noEnforce),"missing enforceSettingReadable refused");
        String[] noCheckPackage=stack(SYSTEM_CHAIN);
        noCheckPackage[0]="android.app.AppOpsManager#noteOp";
        check(!ok(noCheckPackage),"missing checkPackage head refused");
        // boot23 chain: the three helper frames are pinned in order.
        String[] noLid=stack(LID_BEHAVIOR_CHAIN);
        noLid[13]="com.android.server.policy.PhoneWindowManager#getLidState";
        check(!ok(noLid),"lid_behavior chain with getLidState instead of getLidBehavior refused");
        String[] noWakeEnable=stack(LID_BEHAVIOR_CHAIN);
        noWakeEnable[14]="com.android.server.policy.PhoneWindowManager#shouldWakeUpWithHomeIntent";
        check(!ok(noWakeEnable),"lid_behavior chain with shouldWakeUpWithHomeIntent refused");
        String[] noUpdateWake=stack(LID_BEHAVIOR_CHAIN);
        noUpdateWake[15]="com.android.server.policy.PhoneWindowManager#updateRotation";
        check(!ok(noUpdateWake),"lid_behavior chain with updateRotation refused");
        String[] swapped=stack(LID_BEHAVIOR_CHAIN);
        String t=swapped[13];swapped[13]=swapped[14];swapped[14]=t;
        check(!ok(swapped),"getLidBehavior/shouldEnableWakeGestureLp swapped refused");
        // The plain Global.getInt chain (11 direct reads) must NOT match this
        // helper chain, and vice versa: the helper frames are part of the suffix.
        String[] plainAsLid=stack(LID_BEHAVIOR_CHAIN);
        check(!ok(Arrays.copyOf(plainAsLid,10+3+GLOBAL_INT_CHAIN.length-1+TAIL.length)),"lid chain truncated to plain Global getInt refused");
        // Writes are refused wherever they appear.
        for(String write:new String[]{"putString","putIntForUser","insert","deleteSetting","setSetting"}){
            String[] items=stack(SYSTEM_CHAIN);items[5]="com.android.providers.settings.SettingsProvider#"+write;
            check(!ok(items),"provider write refused "+write);
        }
        String[] secureWrite=stack(SECURE_INT_CHAIN);
        secureWrite[10]="android.provider.Settings$Secure#putStringForUser";
        check(!ok(secureWrite),"Secure write frame refused");
        String[] globalWrite=stack(GLOBAL_INT_CHAIN);
        globalWrite[12]="android.provider.Settings$Global#putString";
        check(!ok(globalWrite),"Global write frame refused");
        // Order and completeness for every chain.
        for(String[] chain:CHAINS){
            String[] full=stack(chain);
            List<String> reversed=new ArrayList<>(Arrays.asList(full));
            Collections.reverse(reversed);
            check(!ok(reversed.toArray(new String[0])),"reversed refused "+chain[chain.length-1]);
            for(int i=0;i<full.length;i++){
                // Provider-prefix frames are matched as an ordered subsequence so
                // reflective and proxy caller frames above checkPackage vary; the
                // exact getter chain, provider branch anchor and tail are pinned.
                if(i<10&&i!=5)continue;
                // Removing Secure.getIntForUser leaves the exact observed
                // default_input_method string-read chain, which is legitimate.
                if(chain==SECURE_INT_CHAIN&&i==11)continue;
                List<String> missing=new ArrayList<>(Arrays.asList(full));
                missing.remove(i);
                check(!ok(missing.toArray(new String[0])),"missing frame "+i+" refused "+chain[chain.length-1]);
            }
        }
        System.out.println("PHONE_WINDOW_MANAGER_SETTINGS_READ_GATE_OK cases="+cases+" exact_observed_stack=yes chains_covered=6 reads_covered=23 writes_refused=yes ordered_stack_required=yes real_ui_thread_required=yes desktop_verified=no");
    }
}
