package keal.vm.guest;
import java.util.*;
/** Exact-stack test for the observed WindowManagerService SynchedDeviceConfig
 * DeviceConfig read during SystemServer.startOtherServices. Production gate only. */
public final class WmsDeviceConfigReadPolicyTest {
    private static int cases;
    private static final String[] CONFIG_PREFIX={
        "android.app.AppOpsManager#checkPackage",
        "android.content.ContentProvider#getCallingAttributionSource",
        "android.content.ContentProvider#getCallingPackage",
        "com.android.providers.settings.SettingsProvider#resolveCallingPackage",
        "com.android.providers.settings.SettingsProvider#reportDeviceConfigAccess",
        "com.android.providers.settings.SettingsProvider#call",
        "android.content.ContentProvider#call",
        "android.content.ContentProvider$Transport#call",
        "android.provider.Settings$NameValueCache#getStringsForPrefixStripPrefix",
        "android.provider.Settings$Config#getStrings",
        "android.provider.Settings$Config#getStrings",
        "android.provider.SettingsConfigDataStore#getProperties",
        "android.provider.DeviceConfig#getPropertiesWithoutOverrides",
        "android.provider.DeviceConfig#getProperties"};
    private static final String[] TAIL={
        "android.provider.DeviceConfig#getProperty",
        "android.provider.DeviceConfig#getBoolean",
        "com.android.server.wm.SynchedDeviceConfig#isDeviceConfigFlagEnabled",
        "com.android.server.wm.SynchedDeviceConfig#lambda$updateFlags$0",
        "com.android.server.wm.SynchedDeviceConfig#$r8$lambda$wnSiPqxpYWD7zDbmlb4cH3CKru0",
        "com.android.server.wm.SynchedDeviceConfig$$ExternalSyntheticLambda0#accept",
        "java.util.concurrent.ConcurrentHashMap#forEach",
        "com.android.server.wm.SynchedDeviceConfig#updateFlags",
        "com.android.server.wm.SynchedDeviceConfig#-$$Nest$mupdateFlags",
        "com.android.server.wm.SynchedDeviceConfig$SynchedDeviceConfigBuilder#build",
        "com.android.server.wm.AppCompatConfiguration#<init>",
        "com.android.server.wm.AppCompatConfiguration#<init>",
        "com.android.server.wm.WindowManagerService#main",
        "com.android.server.SystemServer#startOtherServices",
        "com.android.server.SystemServer#run",
        "com.android.server.SystemServer#main"};
    private static String[] stack(){
        String[] out=new String[CONFIG_PREFIX.length+TAIL.length];
        System.arraycopy(CONFIG_PREFIX,0,out,0,CONFIG_PREFIX.length);
        System.arraycopy(TAIL,0,out,CONFIG_PREFIX.length,TAIL.length);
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
        return KealBootstrap.CoreAttributionCheckPackageGate.permits(main,pid,uid,owner,true,actual,query,method,pkg,frames(items));
    }
    private static boolean ok(String[] items){return gate(true,true,true,true,10291,10291,"checkPackage","android",items);}
    private static String[] clone(String[] src){return src.clone();}

    public static void main(String[] a){
        check(ok(stack()),"exact observed WMS SynchedDeviceConfig stack");
        check(!gate(false,true,true,true,10291,10291,"checkPackage","android",stack()),"not system_server main thread");
        check(!gate(true,false,true,true,10291,10291,"checkPackage","android",stack()),"foreign pid");
        check(!gate(true,true,false,true,10291,10291,"checkPackage","android",stack()),"foreign uid");
        check(!gate(true,true,true,false,10291,10291,"checkPackage","android",stack()),"owner replaced");
        check(!gate(true,true,true,true,10291,10300,"checkPackage","android",stack()),"query uid mismatch");
        check(!gate(true,true,true,true,0,0,"checkPackage","android",stack()),"zero uid");
        check(!gate(true,true,true,true,10291,10291,"noteOp","android",stack()),"wrong AppOps method");
        check(!gate(true,true,true,true,10291,10291,"checkPackage","com.other",stack()),"wrong package");
        check(!KealBootstrap.CoreAttributionCheckPackageGate.permits(true,true,true,true,true,10291,10291,"checkPackage","android",null),"null stack");
        // Wrong WindowManagerService caller must not match.
        String[] otherCaller=clone(stack());
        otherCaller[otherCaller.length-4]="com.android.server.wm.SomeOtherService#main";
        check(!ok(otherCaller),"unrelated WMS caller refused");
        // A different DeviceConfig scalar getter is not this observed stack.
        String[] otherScalar=clone(stack());
        otherScalar[CONFIG_PREFIX.length+1]="android.provider.DeviceConfig#getString";
        check(!ok(otherScalar),"different DeviceConfig scalar refused");
        // Writes refused even when the read shape matches.
        for(String write:new String[]{"putString","setConfigSetting","mutateConfigSetting","insert","update","deleteSetting","resetSettings"}){
            String[] items=clone(stack());items[5]="com.android.providers.settings.SettingsProvider#"+write;
            check(!ok(items),"write refused via provider "+write);
        }
        // Order and completeness required.
        List<String> reversed=new ArrayList<>(Arrays.asList(stack()));
        Collections.reverse(reversed);
        check(!ok(reversed.toArray(new String[0])),"reversed stack refused");
        for(int i=0;i<stack().length;i++){
            List<String> missing=new ArrayList<>(Arrays.asList(stack()));
            missing.remove(i);
            check(!ok(missing.toArray(new String[0])),"missing frame "+i+" refused");
        }
        check(!ok(Arrays.copyOf(stack(),stack().length-1)),"missing SystemServer#main refused");
        System.out.println("WMS_DEVICECONFIG_READ_POLICY_OK cases="+cases+" exact_observed_stack=yes writes_refused=yes ordered_stack_required=yes main_thread_required=yes desktop_verified=no");
    }
}
