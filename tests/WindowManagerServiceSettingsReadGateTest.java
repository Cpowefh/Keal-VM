package keal.vm.guest;
import java.util.*;
/** Unit fixture for the original WindowManagerService constructor Settings
 * reads on the real android.display thread. Production gate only. */
public final class WindowManagerServiceSettingsReadGateTest {
    private static int cases;
    private static final String[] HEAD={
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
        "android.provider.Settings$Global#getStringForUser"};
    private static final String[] TAIL={
        "com.android.server.wm.WindowManagerService#<init>",
        "com.android.server.wm.WindowManagerService#$r8$lambda$VwTskmAqpw-fhK_H0R-XQrhQHmE",
        "com.android.server.wm.WindowManagerService$$ExternalSyntheticLambda0#run",
        "android.os.Handler$BlockingRunnable#run",
        "android.os.Handler#handleCallback",
        "android.os.Handler#dispatchMessage",
        "android.os.Looper#loopOnce",
        "android.os.Looper#loop",
        "android.os.HandlerThread#run",
        "com.android.server.ServiceThread#run"};
    private static String[] concat(String[]... parts){
        int size=0;for(String[] part:parts)size+=part.length;
        String[] out=new String[size];int at=0;
        for(String[] part:parts){System.arraycopy(part,0,out,at,part.length);at+=part.length;}
        return out;
    }
    private static String[] scale(String getter){
        return concat(HEAD,new String[]{"android.provider.Settings$Global#getString","android.provider.Settings$Global#getFloat","com.android.server.wm.WindowManagerService#"+getter},TAIL);
    }
    private static String[] globalInt(){
        // The original Global.getInt(ContentResolver,String,int) calls
        // Global.getString first (bytecode 302eb8), so that frame is present.
        return concat(HEAD,new String[]{"android.provider.Settings$Global#getString","android.provider.Settings$Global#getInt"},TAIL);
    }
    private static String[] globalString(){
        return concat(HEAD,new String[]{"android.provider.Settings$Global#getString"},TAIL);
    }
    private static final String[] CONFIG_HEAD={
        "android.app.AppOpsManager#checkPackage",
        "android.content.ContentProvider#getCallingAttributionSource",
        "android.content.ContentProvider#getCallingPackage",
        "com.android.providers.settings.SettingsProvider#resolveCallingPackage",
        "com.android.providers.settings.SettingsProvider#reportDeviceConfigAccess",
        "com.android.providers.settings.SettingsProvider#call",
        "android.content.ContentProvider#call",
        "android.content.ContentProvider$Transport#call",
        "android.provider.Settings$NameValueCache#getStringsForPrefixStripPrefix",
        "android.provider.Settings$NameValueCache#-$$Nest$mgetStringsForPrefixStripPrefix",
        "android.provider.Settings$Config#getStrings",
        "android.provider.Settings$Config#getStrings",
        "android.provider.SettingsConfigDataStore#getProperties",
        "android.provider.DeviceConfig#getPropertiesWithoutOverrides",
        "android.provider.DeviceConfig#getProperties",
        "android.provider.DeviceConfig#getProperty"};
    /** HighRefreshRateDenylist.<init> line 53 - one DeviceConfig property read. */
    private static String[] denylist(){
        return concat(CONFIG_HEAD,new String[]{
            "android.provider.DeviceConfigInterface$1#getProperty",
            "com.android.server.wm.HighRefreshRateDenylist#<init>",
            "com.android.server.wm.HighRefreshRateDenylist#create"},TAIL);
    }
    /** WindowManagerConstants.start() DeviceConfig reads (six observed stacks). */
    private static String[] wmc(String... read){
        return concat(CONFIG_HEAD,read,new String[]{"com.android.server.wm.WindowManagerConstants#start"},TAIL);
    }
    private static String[] wmcLong(){return wmc("android.provider.DeviceConfig#getLong","android.provider.DeviceConfigInterface$1#getLong","com.android.server.wm.WindowManagerConstants#updateSystemGestureExclusionLogDebounceMillis");}
    private static String[] wmcInt(){return wmc("android.provider.DeviceConfig#getInt","android.provider.DeviceConfigInterface$1#getInt","com.android.server.wm.WindowManagerConstants#updateSystemGestureExclusionLimitDp");}
    private static String[] wmcBoolPreQ(){return wmc("android.provider.DeviceConfig#getBoolean","android.provider.DeviceConfigInterface$1#getBoolean","com.android.server.wm.WindowManagerConstants#updateSystemGestureExcludedByPreQStickyImmersive");}
    private static String[] wmcBoolOrient(){return wmc("android.provider.DeviceConfig#getBoolean","android.provider.DeviceConfigInterface$1#getBoolean","com.android.server.wm.WindowManagerConstants#updateIgnoreActivityOrientationRequest");}
    private static String[] wmcPropertyOrient(){return wmc("android.provider.DeviceConfig#getProperty","android.provider.DeviceConfigInterface$1#getProperty","com.android.server.wm.WindowManagerConstants#updateIgnoreActivityOrientationRequest");}
    private static String[] wmcStringOptOut(){return wmc("android.provider.DeviceConfig#getString","android.provider.DeviceConfigInterface$1#getString","com.android.server.wm.WindowManagerConstants#updateOptOutIgnoreActivityOrientationRequestList");}
    /** BlurController.<init> line 92 -> getBlurDisabledSetting line 147. */
    private static String[] blur(){
        return concat(HEAD,new String[]{"android.provider.Settings$Global#getString","android.provider.Settings$Global#getInt",
            "com.android.server.wm.BlurController#getBlurDisabledSetting","com.android.server.wm.BlurController#<init>"},TAIL);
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
    private static boolean permits(boolean thread,boolean pid,boolean uid,boolean owner,int actual,int query,String method,String pkg,String[] items){
        return KealBootstrap.WindowManagerServiceSettingsReadGate.permits(thread,pid,uid,owner,actual,query,method,pkg,frames(items));
    }
    private static boolean ok(String[] items){return permits(true,true,true,true,10291,10291,"checkPackage","android",items);}
    private static String[] clone(String[] src){return src.clone();}

    public static void main(String[] a){
        String[][] all={scale("getWindowAnimationScaleSetting"),scale("getTransitionAnimationScaleSetting"),scale("getAnimatorDurationScaleSetting"),globalInt(),globalString(),denylist(),
            wmcLong(),wmcInt(),wmcBoolPreQ(),wmcBoolOrient(),wmcPropertyOrient(),wmcStringOptOut(),blur()};
        String[] names={"window animation scale","transition animation scale","animator duration scale","force_desktop_mode getInt","wm_display_settings_path getString","HighRefreshRateDenylist DeviceConfig",
            "WindowManagerConstants getLong debounce","WindowManagerConstants getInt exclusion limit","WindowManagerConstants getBoolean preQ","WindowManagerConstants getBoolean orientation","WindowManagerConstants getProperty orientation screens","WindowManagerConstants getString opt-out list","BlurController disable_window_blurs"};
        for(int i=0;i<all.length;i++)check(ok(all[i]),"exact observed WMS "+names[i]+" stack");
        for(int i=0;i<all.length;i++)check(!permits(false,true,true,true,10291,10291,"checkPackage","android",all[i]),"not the real DisplayThread for "+names[i]);
        check(!permits(true,false,true,true,10291,10291,"checkPackage","android",all[0]),"foreign pid");
        check(!permits(true,true,false,true,10291,10291,"checkPackage","android",all[0]),"foreign uid");
        check(!permits(true,true,true,false,10291,10291,"checkPackage","android",all[0]),"owner replaced");
        check(!permits(true,true,true,true,10291,10300,"checkPackage","android",all[0]),"query uid mismatch");
        check(!permits(true,true,true,true,0,0,"checkPackage","android",all[0]),"zero uid");
        check(!permits(true,true,true,true,10291,10291,"noteOp","android",all[0]),"wrong AppOps method");
        check(!permits(true,true,true,true,10291,10291,"checkPackage","com.other",all[0]),"wrong package");
        check(!KealBootstrap.WindowManagerServiceSettingsReadGate.permits(true,true,true,true,10291,10291,"checkPackage","android",null),"null stack");

        // A different scale getter is not one of the observed three.
        check(!ok(scale("getSomeOtherScaleSetting")),"unobserved scale getter refused");
        // The real getInt stack always includes Global#getString; its absence
        // is not the observed original stack.
        check(!ok(concat(HEAD,new String[]{"android.provider.Settings$Global#getInt"},TAIL)),"getInt without getString refused");
        // getInt stack with an unrelated Settings.Global wrapper is refused.
        String[] wrongInt=clone(globalInt());wrongInt[HEAD.length]="android.provider.Settings$Global#getLong";
        check(!ok(wrongInt),"getLong stack refused");
        // A non-WMS caller in the same shape is refused.
        String[] otherCaller=clone(globalString());otherCaller[otherCaller.length-TAIL.length]="com.android.server.wm.SomeOtherService#<init>";
        check(!ok(otherCaller),"unrelated constructor refused");
        // Writes are refused even when the read shape matches.
        for(String write:new String[]{"putStringForUser","setGlobalSetting","delete","reset","insert","update","mutateGlobalSetting"}){
            String[] items=clone(globalString());items[5]="com.android.providers.settings.SettingsProvider#"+write;
            check(!ok(items),"write refused via provider "+write);
            String[] s2=clone(globalString());s2[HEAD.length]="android.provider.Settings$Global#"+write;
            check(!ok(s2),"write refused via Settings.Global "+write);
        }
        // Order and completeness are required.
        for(int i=0;i<all.length;i++){
            List<String> reversed=new ArrayList<>(Arrays.asList(all[i]));
            Collections.reverse(reversed);
            check(!ok(reversed.toArray(new String[0])),"reversed "+names[i]+" refused");
            for(int j=0;j<all[i].length;j++){
                // Removing the getInt frame from the getInt stack leaves exactly
                // the real observed wm_display_settings_path getString-only
                // stack, which is itself a legitimate adapted read.
                if(i==3&&j==HEAD.length+1)continue;
                List<String> missing=new ArrayList<>(Arrays.asList(all[i]));
                missing.remove(j);
                check(!ok(missing.toArray(new String[0])),"missing frame "+j+" of "+names[i]+" refused");
            }
        }
        check(!ok(Arrays.copyOf(globalString(),globalString().length-1)),"missing ServiceThread#run refused");
        // The denylist read needs its exact DeviceConfigInterface and create frames.
        check(!ok(concat(CONFIG_HEAD,new String[]{"com.android.server.wm.HighRefreshRateDenylist#<init>","com.android.server.wm.HighRefreshRateDenylist#create"},TAIL)),"denylist without DeviceConfigInterface refused");
        check(!ok(concat(CONFIG_HEAD,new String[]{"android.provider.DeviceConfigInterface$1#getProperty","com.android.server.wm.HighRefreshRateDenylist#<init>"},TAIL)),"denylist without create refused");
        // A getString-chain prefix must not satisfy the DeviceConfig prefix read.
        String[] wrongPrefix=clone(denylist());
        wrongPrefix[8]="android.provider.Settings$NameValueCache#getStringForUser";
        check(!ok(wrongPrefix),"denylist with wrong provider prefix refused");
        // WindowManagerConstants reads need their exact scalar getter and updater frames.
        check(!ok(wmc("android.provider.DeviceConfig#getInt","android.provider.DeviceConfigInterface$1#getInt","com.android.server.wm.WindowManagerConstants#updateSystemGestureExclusionLogDebounceMillis")),"wrong WMC updater refused");
        check(!ok(wmc("android.provider.DeviceConfigInterface$1#getInt","com.android.server.wm.WindowManagerConstants#updateSystemGestureExclusionLimitDp")),"WMC int without DeviceConfig frame refused");
        // DeviceConfigInterface$1.getProperty forwards to DeviceConfig.getProperty
        // (bytecode 2fb058), so the observed stack carries both frames.
        check(!ok(wmc("android.provider.DeviceConfigInterface$1#getProperty","com.android.server.wm.WindowManagerConstants#updateIgnoreActivityOrientationRequest")),"WMC property without DeviceConfig frame refused");
        String[] wmcOtherCaller=clone(wmcInt());
        wmcOtherCaller[wmcOtherCaller.length-TAIL.length-1]="com.android.server.wm.SomeOtherConstants#start";
        check(!ok(wmcOtherCaller),"WMC with different start caller refused");
        // The blur read needs its exact getter and constructor frames.
        check(!ok(concat(HEAD,new String[]{"android.provider.Settings$Global#getString","android.provider.Settings$Global#getInt","com.android.server.wm.BlurController#<init>"},TAIL)),"blur without getBlurDisabledSetting refused");
        check(!ok(concat(HEAD,new String[]{"android.provider.Settings$Global#getString","com.android.server.wm.BlurController#getBlurDisabledSetting","com.android.server.wm.BlurController#<init>"},TAIL)),"blur without Global#getInt refused");
        String[] blurOther=clone(blur());
        blurOther[blurOther.length-TAIL.length-1]="com.android.server.wm.OtherController#<init>";
        check(!ok(blurOther),"blur with different constructor refused");
        System.out.println("WINDOW_MANAGER_SERVICE_SETTINGS_READ_GATE_OK cases="+cases+" observed_stacks="+all.length+" writes_refused=yes ordered_stack_required=yes real_thread_identity_required=yes desktop_verified=no");
    }
}
