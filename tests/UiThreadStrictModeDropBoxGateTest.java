package keal.vm.guest;
import java.util.*;
/** Unit fixture for the boot24 android.ui StrictMode DropBox tag-read gate.
 * The stack below is the verbatim boot24 FATAL stack (frames 4..38 of
 * boot24/boot_stderr.log line 17462+), including the generated reflective and
 * proxy frames. Production gate only; no device, no provider, no desktop. */
public final class UiThreadStrictModeDropBoxGateTest {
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
        "java.lang.reflect.Method#invoke",
        "keal.vm.guest.KealBootstrap#lambda$installAlarmDateChangeClient$10",
        "keal.vm.guest.KealBootstrap$$ExternalSyntheticLambda6#invoke",
        "java.lang.reflect.Proxy#invoke",
        "$Proxy5#handleApplicationStrictModeViolation",
        "android.os.StrictMode#handleApplicationStrictModeViolation",
        "android.os.StrictMode#-$$Nest$smhandleApplicationStrictModeViolation",
        "android.os.StrictMode$AndroidBlockGuardPolicy#onThreadPolicyViolation",
        "android.os.StrictMode$AndroidBlockGuardPolicy#lambda$handleViolationWithTimingAttempt$0",
        "android.os.StrictMode$AndroidBlockGuardPolicy#$r8$lambda$8cEr3yopH2m54_yi5FS7GfNsTW0",
        "android.os.StrictMode$AndroidBlockGuardPolicy$$ExternalSyntheticLambda1#run",
        "android.os.Handler#handleCallback",
        "android.os.Handler#dispatchMessage",
        "android.os.Looper#loopOnce",
        "android.os.Looper#loop",
        "android.os.HandlerThread#run",
        "com.android.server.ServiceThread#run",
        "com.android.server.UiThread#run"};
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
    private static boolean permits(boolean ui,boolean pid,boolean uid,boolean owner,int actual,int query,String method,String pkg,String[] items){
        return KealBootstrap.UiThreadStrictModeDropBoxGate.permits(ui,pid,uid,owner,actual,query,method,pkg,items==null?null:frames(items));
    }
    private static boolean ok(String[] items){return permits(true,true,true,true,10291,10291,"checkPackage","android",items);}

    public static void main(String[] a){
        check(ok(STACK),"exact observed boot24 android.ui StrictMode DropBox stack");
        // Thread and caller identity.
        check(!permits(false,true,true,true,10291,10291,"checkPackage","android",STACK),"not the real UiThread");
        check(!permits(true,false,true,true,10291,10291,"checkPackage","android",STACK),"foreign pid");
        check(!permits(true,true,false,true,10291,10291,"checkPackage","android",STACK),"foreign uid");
        check(!permits(true,true,true,false,10291,10291,"checkPackage","android",STACK),"owner replaced");
        check(!permits(true,true,true,true,10291,10300,"checkPackage","android",STACK),"query uid mismatch");
        check(!permits(true,true,true,true,0,0,"checkPackage","android",STACK),"zero uid");
        check(!permits(true,true,true,true,10291,10291,"noteOp","android",STACK),"wrong AppOps method");
        check(!permits(true,true,true,true,10291,10291,"checkPackage","com.other",STACK),"wrong package");
        check(!KealBootstrap.UiThreadStrictModeDropBoxGate.permits(true,true,true,true,10291,10291,"checkPackage","android",null),"null stack");
        // The reporter identity is required, not just the DropBox shape.
        String[] noStrict=new String[STACK.length];System.arraycopy(STACK,0,noStrict,0,STACK.length);
        noStrict[22]="android.os.Handler#handleCallback";
        check(!ok(noStrict),"missing StrictMode reporter refused");
        String[] noBlockGuard=new String[STACK.length];System.arraycopy(STACK,0,noBlockGuard,0,STACK.length);
        noBlockGuard[24]="android.os.Handler#handleCallback";
        check(!ok(noBlockGuard),"missing BlockGuardPolicy refused");
        // A different AMS DropBox path is not this gate.
        String[] errorBox=new String[STACK.length];System.arraycopy(STACK,0,errorBox,0,STACK.length);
        errorBox[15]="com.android.server.am.ActivityManagerService#addErrorToDropBox";
        check(!ok(errorBox),"addErrorToDropBox shape refused");
        String[] noAms=new String[STACK.length];System.arraycopy(STACK,0,noAms,0,STACK.length);
        noAms[16]="com.android.server.am.ActivityManagerService#handleApplicationCrash";
        check(!ok(noAms),"handleApplicationCrash shape refused");
        // A different DropBox tag reader is not this gate.
        String[] noTag=new String[STACK.length];System.arraycopy(STACK,0,noTag,0,STACK.length);
        noTag[12]="com.android.server.DropBoxManagerService#addText";
        check(!ok(noTag),"non-isTagEnabled DropBox frame refused");
        // boot24 shows Global.getString directly: the getInt frame is absent and
        // a getInt-based stack is a different (non-observed) shape.
        String[] withGetInt=new String[STACK.length+1];
        System.arraycopy(STACK,0,withGetInt,0,12);
        withGetInt[12]="android.provider.Settings$Global#getInt";
        System.arraycopy(STACK,12,withGetInt,13,STACK.length-12);
        check(ok(withGetInt),"Global.getInt insertion tolerated as ordered subsequence");
        // Provider-side ordering is pinned.
        String[] noEnforce=new String[STACK.length];System.arraycopy(STACK,0,noEnforce,0,STACK.length);
        noEnforce[4]="com.android.providers.settings.SettingsProvider#enforceNonRestricted";
        check(!ok(noEnforce),"missing enforceSettingReadable refused");
        String[] secureBranch=new String[STACK.length];System.arraycopy(STACK,0,secureBranch,0,STACK.length);
        secureBranch[5]="com.android.providers.settings.SettingsProvider#getSecureSetting";
        check(!ok(secureBranch),"Secure provider branch refused");
        String[] systemBranch=new String[STACK.length];System.arraycopy(STACK,0,systemBranch,0,STACK.length);
        systemBranch[5]="com.android.providers.settings.SettingsProvider#getSystemSetting";
        check(!ok(systemBranch),"System provider branch refused");
        String[] noNameValueCache=new String[STACK.length];System.arraycopy(STACK,0,noNameValueCache,0,STACK.length);
        noNameValueCache[9]="android.provider.Settings$NameValueCache#putStringForUser";
        check(!ok(noNameValueCache),"NameValueCache write refused");
        // The UiThread bottom is pinned: a DisplayThread bottom is another gate.
        String[] displayBottom=new String[STACK.length];System.arraycopy(STACK,0,displayBottom,0,STACK.length);
        displayBottom[displayBottom.length-1]="com.android.server.DisplayThread#run";
        check(!ok(displayBottom),"DisplayThread bottom refused");
        String[] ioBottom=new String[STACK.length];System.arraycopy(STACK,0,ioBottom,0,STACK.length);
        ioBottom[ioBottom.length-1]="android.os.HandlerThread#run";
        check(!ok(ioBottom),"non-UiThread bottom refused");
        String[] truncated=Arrays.copyOf(STACK,STACK.length-1);
        check(!ok(truncated),"truncated UiThread tail refused");
        // Writes are refused wherever they appear.
        for(String write:new String[]{"putString","putStringForUser","setGlobalSetting","delete","reset","insert","update","mutateGlobalSetting"}){
            String[] items=new String[STACK.length];System.arraycopy(STACK,0,items,0,STACK.length);
            items[5]="com.android.providers.settings.SettingsProvider#"+write;
            check(!ok(items),"provider write refused "+write);
        }
        String[] globalWrite=new String[STACK.length];System.arraycopy(STACK,0,globalWrite,0,STACK.length);
        globalWrite[11]="android.provider.Settings$Global#putString";
        check(!ok(globalWrite),"Global write frame refused");
        // Order and completeness of the pinned tail.
        List<String> reversed=new ArrayList<>(Arrays.asList(STACK));
        Collections.reverse(reversed);
        check(!ok(reversed.toArray(new String[0])),"reversed stack refused");
        for(int i=STACK.length-7;i<STACK.length;i++){
            List<String> missing=new ArrayList<>(Arrays.asList(STACK));
            missing.remove(i);
            check(!ok(missing.toArray(new String[0])),"missing tail frame "+i+" refused");
        }
        for(int i=0;i<17;i++){
            List<String> missing=new ArrayList<>(Arrays.asList(STACK));
            missing.remove(i);
            check(!ok(missing.toArray(new String[0])),"missing head frame "+i+" refused");
        }
        System.out.println("UI_THREAD_STRICTMODE_DROPBOX_GATE_OK cases="+cases+" exact_observed_stack=yes writes_refused=yes ordered_stack_required=yes real_ui_thread_required=yes reporter_identity_required=yes desktop_verified=no");
    }
}
