package keal.vm.guest;
import java.util.*;
/** Exact-stack test for the observed DisplayPolicy.<init> read of
 * Settings.Secure "nav_bar_force_visible" through
 * ForceShowNavBarSettingsObserver.isEnabled during SystemServer.startOtherServices.
 * Production gate only. */
public final class DisplayPolicySecureReadGateTest {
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
        "com.android.internal.policy.ForceShowNavBarSettingsObserver#isEnabled",
        "com.android.server.wm.DisplayPolicy#<init>",
        "com.android.server.wm.DisplayContent#<init>",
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
        return KealBootstrap.DisplayPolicySecureReadGate.permits(main,pid,uid,owner,actual,query,method,pkg,frames(items));
    }
    private static boolean ok(String[] items){return gate(true,true,true,true,10291,10291,"checkPackage","android",items);}
    private static String[] clone(String[] src){return src.clone();}

    public static void main(String[] a){
        check(ok(stack()),"exact observed DisplayPolicy force-show-nav-bar secure read");
        // Identity and method preconditions.
        check(!gate(false,true,true,true,10291,10291,"checkPackage","android",stack()),"not system_server main thread");
        check(!gate(true,false,true,true,10291,10291,"checkPackage","android",stack()),"foreign pid");
        check(!gate(true,true,false,true,10291,10291,"checkPackage","android",stack()),"foreign uid");
        check(!gate(true,true,true,false,10291,10291,"checkPackage","android",stack()),"owner replaced");
        check(!gate(true,true,true,true,10291,10300,"checkPackage","android",stack()),"query uid mismatch");
        check(!gate(true,true,true,true,0,0,"checkPackage","android",stack()),"zero uid");
        check(!gate(true,true,true,true,10291,10291,"noteOp","android",stack()),"wrong AppOps method");
        check(!gate(true,true,true,true,10291,10291,"checkPackage","com.other",stack()),"wrong package");
        check(!KealBootstrap.DisplayPolicySecureReadGate.permits(true,true,true,true,10291,10291,"checkPackage","android",null),"null stack");

        // Each required frame must be present and in order.
        for(int i=0;i<stack().length;i++){
            List<String> missing=new ArrayList<>(Arrays.asList(stack()));
            missing.remove(i);
            check(!ok(missing.toArray(new String[0])),"missing frame "+i+" refused");
        }
        List<String> reversed=new ArrayList<>(Arrays.asList(stack()));
        Collections.reverse(reversed);
        check(!ok(reversed.toArray(new String[0])),"reversed stack refused");

        // A different Secure getter or key caller is not this observed stack.
        String[] otherGetter=clone(stack());
        otherGetter[PREFIX.length+1]="android.provider.Settings$Secure#getLongForUser";
        check(!ok(otherGetter),"different Secure getter refused");
        String[] otherObserver=clone(stack());
        otherObserver[PREFIX.length+2]="com.android.internal.policy.OtherSettingsObserver#isEnabled";
        check(!ok(otherObserver),"different observer refused");
        String[] otherConstructor=clone(stack());
        otherConstructor[PREFIX.length+3]="com.android.server.wm.OtherPolicy#<init>";
        check(!ok(otherConstructor),"different policy constructor refused");
        // The stack must reach ServiceThread-less main entry exactly; a deeper
        // or different SystemServer entry cannot match.
        String[] otherEntry=clone(stack());
        otherEntry[otherEntry.length-5]="com.android.server.SystemServer#startBootstrapServices";
        check(!ok(otherEntry),"different SystemServer entry refused");
        // A stack truncated before the real reflective tail is refused.
        check(!ok(Arrays.copyOf(stack(),stack().length-1)),"truncated before RuntimeInit#main refused");
        check(!ok(Arrays.copyOf(stack(),stack().length-2)),"truncated before nativeFinishInit refused");
        check(!ok(Arrays.copyOf(stack(),stack().length-3)),"truncated before KealBootstrap#main refused");

        // Writes are refused even when the read shape matches.
        for(String write:new String[]{"putString","insert","update","deleteSetting","setSecureSetting"}){
            String[] items=clone(stack());items[5]="com.android.providers.settings.SettingsProvider#"+write;
            check(!ok(items),"write refused via provider "+write);
        }
        String[] secureWrite=clone(stack());
        secureWrite[PREFIX.length]="android.provider.Settings$Secure#putStringForUser";
        check(!ok(secureWrite),"Secure write frame refused");

        rotationChecks();
        configurationChecks();
        System.out.println("DISPLAY_POLICY_SECURE_READ_GATE_OK cases="+cases+" exact_observed_stack=yes writes_refused=yes ordered_stack_required=yes main_thread_required=yes rotation_reads_covered=4 configuration_reads_covered=2 desktop_verified=no");
    }

    // ---- DisplayContent.<init> -> setWindowingMode -> DisplayPolicy.onConfigurationChanged ----
    private static final String[] CFG_PREFIX={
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
    private static final String[] CFG_MID={
        "com.android.server.wm.DisplayPolicy#onConfigurationChanged",
        "com.android.server.wm.DisplayContent#onConfigurationChanged",
        "com.android.server.wm.ConfigurationContainer#onRequestedOverrideConfigurationChanged",
        "com.android.server.wm.WindowContainer#onRequestedOverrideConfigurationChanged",
        "com.android.server.wm.DisplayArea#onRequestedOverrideConfigurationChanged",
        "com.android.server.wm.DisplayContent#onRequestedOverrideConfigurationChanged"};
    private static final String[] CFG_ROOT_A={
        "com.android.server.wm.ConfigurationContainer#setWindowingMode",
        "com.android.server.wm.DisplayContent#<init>"};
    private static final String[] CFG_ROOT_B={
        "com.android.server.wm.DisplayContent#onParentChanged",
        "com.android.server.wm.WindowContainer#setParent",
        "com.android.server.wm.WindowContainer#addChild"};
    private static final String[] CFG_TAIL={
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
    private static String[] cfgStack(String getter){return cfgStack(getter,CFG_ROOT_A);}
    private static String[] cfgStack(String getter,String[] root){
        String[] mid={"android.provider.Settings$Secure#getStringForUser",
            "android.provider.Settings$Secure#getFloatForUser",getter};
        String[] out=new String[CFG_PREFIX.length+mid.length+CFG_MID.length+root.length+CFG_TAIL.length];
        int at=0;
        System.arraycopy(CFG_PREFIX,0,out,at,CFG_PREFIX.length);at+=CFG_PREFIX.length;
        System.arraycopy(mid,0,out,at,mid.length);at+=mid.length;
        System.arraycopy(CFG_MID,0,out,at,CFG_MID.length);at+=CFG_MID.length;
        System.arraycopy(root,0,out,at,root.length);at+=root.length;
        System.arraycopy(CFG_TAIL,0,out,at,CFG_TAIL.length);
        return out;
    }
    private static boolean cfg(boolean main,String[] items){
        return KealBootstrap.DisplayPolicySecureReadGate.permitsDisplayPolicyConfiguration(main,true,true,true,10291,10291,"checkPackage","android",items==null?null:frames(items));
    }
    private static void configurationChecks(){
        String left="com.android.internal.policy.GestureNavigationSettingsObserver#getLeftSensitivity";
        String right="com.android.internal.policy.GestureNavigationSettingsObserver#getRightSensitivity";
        check(cfg(true,cfgStack(left)),"exact observed onConfigurationChanged left sensitivity read (setWindowingMode)");
        check(cfg(true,cfgStack(right)),"exact observed onConfigurationChanged right sensitivity read (setWindowingMode)");
        // boot18 real stack: parent changed through addChild/setParent.
        check(cfg(true,cfgStack(left,CFG_ROOT_B)),"exact observed onConfigurationChanged left read (onParentChanged)");
        check(cfg(true,cfgStack(right,CFG_ROOT_B)),"exact observed onConfigurationChanged right read (onParentChanged)");
        check(!cfg(false,cfgStack(left)),"configuration read off main thread refused");
        check(!cfg(true,null),"configuration null stack refused");
        // A different gesture getter is not this observed path.
        check(!cfg(true,cfgStack("com.android.internal.policy.GestureNavigationSettingsObserver#getEdgeWidth")),"other gesture getter refused");
        // getIntForUser is not the float reader used here.
        String[] intReader=cfgStack(left);
        intReader[CFG_PREFIX.length+1]="android.provider.Settings$Secure#getIntForUser";
        check(!cfg(true,intReader),"int reader refused for configuration path");
        // System provider getter is not this Secure read.
        String[] systemProvider=cfgStack(left);
        systemProvider[5]="com.android.providers.settings.SettingsProvider#getSystemSetting";
        check(!cfg(true,systemProvider),"configuration with System provider getter refused");
        // Other callers of the same gesture getter are refused.
        String[] otherCaller=cfgStack(left);
        otherCaller[CFG_PREFIX.length+3]="com.android.server.wm.OtherPolicy#onConfigurationChanged";
        check(!cfg(true,otherCaller),"different onConfigurationChanged caller refused");
        String[] otherEntry=cfgStack(left);
        otherEntry[CFG_PREFIX.length+10]="com.android.server.wm.OtherContainer#setWindowingMode";
        check(!cfg(true,otherEntry),"different setWindowingMode caller refused");
        // Mixing the two observed roots must not match either exact variant.
        String[] mixedRoot=cfgStack(left);
        mixedRoot[CFG_PREFIX.length+10]="com.android.server.wm.DisplayContent#onParentChanged";
        check(!cfg(true,mixedRoot),"mixed parent-path root refused");
        String[] missingAddChild=cfgStack(left,CFG_ROOT_B);
        List<String> noAddChild=new ArrayList<>(Arrays.asList(missingAddChild));
        noAddChild.remove(missingAddChild.length-1);
        check(!cfg(true,noAddChild.toArray(new String[0])),"parent path without addChild refused");
        // Truncation and writes.
        check(!cfg(true,Arrays.copyOf(cfgStack(left),cfgStack(left).length-1)),"configuration truncated tail refused");
        for(String write:new String[]{"putString","putFloatForUser","insert","deleteSetting"}){
            String[] items=cfgStack(left);items[5]="com.android.providers.settings.SettingsProvider#"+write;
            check(!cfg(true,items),"configuration write refused via "+write);
        }
        for(int i=0;i<cfgStack(left).length;i++){
            List<String> missing=new ArrayList<>(Arrays.asList(cfgStack(left)));
            missing.remove(i);
            check(!cfg(true,missing.toArray(new String[0])),"configuration missing frame "+i+" refused");
        }
    }

    // ---- DisplayRotation.<init> -> SettingsObserver.observe -> updateSettings ----
    private static final String[] ROT_PREFIX={
        "android.app.AppOpsManager#checkPackage",
        "android.content.ContentProvider#getCallingAttributionSource",
        "android.content.ContentProvider#getCallingPackage",
        "com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow",
        "com.android.providers.settings.SettingsProvider#enforceSettingReadable"};
    private static final String[] ROT_TAIL={
        "com.android.server.wm.DisplayRotation#updateSettings",
        "com.android.server.wm.DisplayRotation#-$$Nest$mupdateSettings",
        "com.android.server.wm.DisplayRotation$SettingsObserver#observe",
        "com.android.server.wm.DisplayRotation#<init>",
        "com.android.server.wm.DisplayRotation#<init>",
        "com.android.server.wm.DisplayContent#<init>",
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
    private static String[] rotStack(boolean secure){
        String settings=secure?"android.provider.Settings$Secure":"android.provider.Settings$System";
        String provider=secure?"com.android.providers.settings.SettingsProvider#getSecureSetting":"com.android.providers.settings.SettingsProvider#getSystemSetting";
        String[] mid={provider,
            "com.android.providers.settings.SettingsProvider#call",
            "android.content.ContentProvider#call",
            "android.content.ContentProvider$Transport#call",
            "android.provider.Settings$NameValueCache#getStringForUser",
            settings+"#getStringForUser",settings+"#getIntForUser"};
        String[] out=new String[ROT_PREFIX.length+mid.length+ROT_TAIL.length];
        System.arraycopy(ROT_PREFIX,0,out,0,ROT_PREFIX.length);
        System.arraycopy(mid,0,out,ROT_PREFIX.length,mid.length);
        System.arraycopy(ROT_TAIL,0,out,ROT_PREFIX.length+mid.length,ROT_TAIL.length);
        return out;
    }
    private static boolean rot(boolean main,String[] items){
        return KealBootstrap.DisplayPolicySecureReadGate.permitsRotation(main,true,true,true,10291,10291,"checkPackage","android",items==null?null:frames(items));
    }
    private static void rotationChecks(){
        // Both bytecode-verified reads of updateSettings: Secure and System.
        check(rot(true,rotStack(true)),"exact observed DisplayRotation Secure read");
        check(rot(true,rotStack(false)),"exact DisplayRotation System read");
        check(!rot(false,rotStack(true)),"rotation read off main thread refused");
        check(!rot(true,null),"rotation null stack refused");
        // Secure path must not accept a System provider getter and vice versa.
        String[] wrongProvider=rotStack(true);
        wrongProvider[5]="com.android.providers.settings.SettingsProvider#getSystemSetting";
        check(!rot(true,wrongProvider),"Secure stack with System provider getter refused");
        String[] wrongSettings=rotStack(true);
        wrongSettings[wrongSettings.length-ROT_TAIL.length-1]="android.provider.Settings$System#getIntForUser";
        check(!rot(true,wrongSettings),"Secure stack with System getter refused");
        // Other rotation callers are not this constructor path.
        String[] otherObserver=rotStack(true);
        otherObserver[ROT_PREFIX.length+8]="com.android.server.wm.OtherObserver#observe";
        check(!rot(true,otherObserver),"different observe caller refused");
        String[] otherCtor=rotStack(true);
        otherCtor[ROT_PREFIX.length+11]="com.android.server.wm.OtherRotation#<init>";
        check(!rot(true,otherCtor),"different rotation constructor refused");
        // The real stack has two DisplayRotation.<init> frames; a stack with
        // only one is not the observed path and must be refused.
        String[] singleCtor=rotStack(true);
        int firstCtor=-1;for(int i=0;i<singleCtor.length;i++)if(singleCtor[i].equals("com.android.server.wm.DisplayRotation#<init>")){firstCtor=i;break;}
        List<String> oneCtor=new ArrayList<>(Arrays.asList(singleCtor));oneCtor.remove(firstCtor+1);
        check(!rot(true,oneCtor.toArray(new String[0])),"single DisplayRotation constructor frame refused");
        // Truncation and writes are refused.
        check(!rot(true,Arrays.copyOf(rotStack(true),rotStack(true).length-1)),"rotation truncated tail refused");
        for(String write:new String[]{"putString","putIntForUser","insert","deleteSetting"}){
            String[] items=rotStack(true);
            items[5]="com.android.providers.settings.SettingsProvider#"+write;
            check(!rot(true,items),"rotation write refused via "+write);
        }
        for(int i=0;i<rotStack(true).length;i++){
            List<String> missing=new ArrayList<>(Arrays.asList(rotStack(true)));
            missing.remove(i);
            check(!rot(true,missing.toArray(new String[0])),"rotation missing frame "+i+" refused");
        }
    }
}
