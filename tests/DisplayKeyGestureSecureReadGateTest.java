package keal.vm.guest;

import java.util.*;

/** Unit fixture for the original KeyGestureController Settings.Secure read gate.
 * Exercises the production gate only; no device, no provider, no desktop. */
public final class DisplayKeyGestureSecureReadGateTest {
    private static int cases;
    private static final String[] TAIL={
        "android.os.Handler#handleCallback",
        "android.os.Handler#dispatchMessage",
        "android.os.Looper#loopOnce",
        "android.os.Looper#loop",
        "android.os.HandlerThread#run",
        "com.android.server.ServiceThread#run"};
    private static final String[] HEAD={
        "android.app.AppOpsManager#checkPackage",
        "android.content.ContentProvider#getCallingAttributionSource",
        "android.content.ContentProvider#getCallingPackage",
        "com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow",
        "com.android.providers.settings.SettingsProvider#enforceSettingReadable"};
    private static final String[] CALL={
        "com.android.providers.settings.SettingsProvider#call",
        "android.content.ContentProvider#call",
        "android.content.ContentProvider$Transport#call",
        "android.provider.Settings$NameValueCache#getStringForUser"};
    /** KeyGestureController.java:209 - Settings.Secure.getIntForUser. */
    private static String[] secure(){
        return concat(HEAD,new String[]{"com.android.providers.settings.SettingsProvider#getSecureSetting"},
                CALL,new String[]{"android.provider.Settings$Secure#getStringForUser","android.provider.Settings$Secure#getIntForUser"},
                new String[]{"com.android.server.input.KeyGestureController#initBehaviorsFromSettings"},TAIL);
    }
    /** KeyGestureController.java:213 - Settings.Global.getInt. */
    private static String[] global(){
        return concat(HEAD,new String[]{"com.android.providers.settings.SettingsProvider#getGlobalSetting"},
                CALL,new String[]{"android.provider.Settings$Global#getStringForUser","android.provider.Settings$Global#getString","android.provider.Settings$Global#getInt"},
                new String[]{"com.android.server.input.KeyGestureController#initBehaviorsFromSettings"},TAIL);
    }
    private static String[] concat(String[]... parts){
        int size=0;for(String[] part:parts)size+=part.length;
        String[] out=new String[size];int at=0;
        for(String[] part:parts){System.arraycopy(part,0,out,at,part.length);at+=part.length;}
        return out;
    }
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
        return KealBootstrap.DisplayKeyGestureSecureReadGate.permits(thread,pid,uid,owner,actual,query,method,pkg,frames(items));
    }
    private static boolean ok(String[] items){return permits(true,true,true,true,10291,10291,"checkPackage","android",items);}

    public static void main(String[] a){
        check(ok(secure()),"exact observed Secure stack");
        check(ok(global()),"exact observed Global stack");
        check(!permits(false,true,true,true,10291,10291,"checkPackage","android",secure()),"not the real DisplayThread");
        check(!permits(true,false,true,true,10291,10291,"checkPackage","android",secure()),"foreign pid");
        check(!permits(true,true,false,true,10291,10291,"checkPackage","android",secure()),"foreign uid");
        check(!permits(true,true,true,false,10291,10291,"checkPackage","android",secure()),"owner replaced");
        check(!permits(true,true,true,true,10291,10300,"checkPackage","android",secure()),"query uid mismatch");
        check(!permits(true,true,true,true,0,0,"checkPackage","android",secure()),"zero uid");
        check(!permits(true,true,true,true,10291,10291,"noteOp","android",secure()),"wrong AppOps method");
        check(!permits(true,true,true,true,10291,10291,"checkPackage","com.other",secure()),"wrong package");
        check(!KealBootstrap.DisplayKeyGestureSecureReadGate.permits(true,true,true,true,10291,10291,"checkPackage","android",null),"null stack");
        // Writes are refused even when the read shape matches.
        for(String write:new String[]{"putStringForUser","setSecureSetting","delete","reset","insert","update","mutateSecureSetting"}){
            String[] items=secure();items[5]="com.android.providers.settings.SettingsProvider#"+write;
            check(!ok(items),"write refused via provider "+write);
            String[] s2=secure();s2[10]="android.provider.Settings$Secure#"+write;
            check(!ok(s2),"write refused via Settings.Secure "+write);
        }
        // Order and completeness are required.
        List<String> reversed=new ArrayList<>(Arrays.asList(secure()));
        Collections.reverse(reversed);
        check(!ok(reversed.toArray(new String[0])),"reversed stack refused");
        String[] missing=new String[secure().length-1];
        System.arraycopy(secure(),0,missing,0,5);
        System.arraycopy(secure(),6,missing,5,secure().length-6);
        check(!ok(missing),"missing enforceSettingReadable refused");
        check(!ok(Arrays.copyOf(secure(),secure().length-1)),"missing bottom frame refused");
        // System table and unrelated callers are not part of this initializer.
        String[] system=secure();system[5]="com.android.providers.settings.SettingsProvider#getSystemSetting";
        check(!ok(system),"System stack refused");
        String[] other=secure();other[13]="com.android.server.input.SomeOtherController#initBehaviorsFromSettings";
        check(!ok(other),"unrelated caller refused");
        // A Global read missing its getInt frame is not the observed stack.
        String[] globalShort=global();
        // Drop exactly one frame: Settings$Global#getInt at index 12.
        String[] shortStack=new String[globalShort.length-1];
        System.arraycopy(globalShort,0,shortStack,0,12);
        System.arraycopy(globalShort,13,shortStack,12,globalShort.length-13);
        check(!ok(shortStack),"Global without getInt refused");
        System.out.println("DISPLAY_KEY_GESTURE_SECURE_READ_GATE_OK cases="+cases+" secure_and_global_exact=yes writes_refused=yes ordered_stack_required=yes real_thread_identity_required=yes desktop_verified=no");
    }
}
