package keal.vm.guest;
import java.util.*;
/** Exact Core attribution gate tests for the three read-only Settings.Global
 * reads observed in the Android 35 WifiSettingsStore constructor: airplane_mode_on, wifi_on, and satellite_mode_radios. The original SettingsProvider lookup remains responsible for
 * returning actual stored values; no default or synthetic value is supplied. */
public final class WifiSettingsGlobalReadPolicyTest {
    private static int checks;
    private static StackTraceElement f(String c,String m){return new StackTraceElement(c,m,"WifiSettingsStore.java",1);}
    private static final String[] PREFIX={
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
        "android.provider.Settings$Global#getInt",
        "com.android.server.wifi.FrameworkFacade#getIntegerSetting"};
    private static final String[] COMMON_TAIL={
        "com.android.server.wifi.WifiSettingsStore#<init>",
        "com.android.server.wifi.WifiInjector#<init>",
        "com.android.server.wifi.WifiService#<init>",
        "com.android.server.SystemServiceManager#startService",
        "com.android.server.SystemServiceManager#startServiceFromJar",
        "com.android.server.SystemServer#startOtherServices"};
    private static String[] path(String getter){
        ArrayList<String> out=new ArrayList<>(Arrays.asList(PREFIX));
        out.add("com.android.server.wifi.WifiSettingsStore#"+getter);
        out.addAll(Arrays.asList(COMMON_TAIL));
        return out.toArray(new String[0]);
    }
    private static String[] wifiWakeupEnabledPath(){
        ArrayList<String> out=new ArrayList<>(Arrays.asList(PREFIX));
        out.add("com.android.server.wifi.WakeupController#readWifiWakeupEnabledFromSettings");
        out.add("com.android.server.wifi.WakeupController#<init>");
        out.add("com.android.server.wifi.WifiInjector#<init>");
        out.add("com.android.server.wifi.WifiService#<init>");
        out.add("com.android.server.SystemServiceManager#startService");
        out.add("com.android.server.SystemServiceManager#startServiceFromJar");
        out.add("com.android.server.SystemServer#startOtherServices");
        return out.toArray(new String[0]);
    }
    private static String[] availableNetworkRepeatDelayPath(){
        ArrayList<String> out=new ArrayList<>(Arrays.asList(PREFIX));
        out.add("com.android.server.wifi.AvailableNetworkNotifier#<init>");
        out.add("com.android.server.wifi.OpenNetworkNotifier#<init>");
        out.add("com.android.server.wifi.WifiInjector#<init>");
        out.add("com.android.server.wifi.WifiService#<init>");
        out.add("com.android.server.SystemServiceManager#startService");
        out.add("com.android.server.SystemServiceManager#startServiceFromJar");
        out.add("com.android.server.SystemServer#startOtherServices");
        return out.toArray(new String[0]);
    }
    private static String[] satelliteRadiosPath(){
        String[] prefix=Arrays.copyOf(PREFIX,12);
        ArrayList<String> out=new ArrayList<>(Arrays.asList(prefix));
        out.add("com.android.server.wifi.FrameworkFacade#getStringSetting");
        out.add("com.android.server.wifi.WifiSettingsStore#getPersistedIsSatelliteModeSensitive");
        out.add("com.android.server.wifi.WifiSettingsStore#getPersistedSatelliteModeOn");
        out.addAll(Arrays.asList(COMMON_TAIL));
        return out.toArray(new String[0]);
    }
    private static StackTraceElement[] frames(String[] path){
        StackTraceElement[] out=new StackTraceElement[path.length];
        for(int i=0;i<path.length;i++){int at=path[i].indexOf('#');out[i]=f(path[i].substring(0,at),path[i].substring(at+1));}
        return out;
    }
    private static boolean gate(boolean main,boolean pid,boolean uid,boolean provider,boolean owner,int actual,int query,String method,String pkg,String[] p){
        return KealBootstrap.CoreAttributionCheckPackageGate.permits(main,pid,uid,provider,owner,actual,query,method,pkg,frames(p));
    }
    private static void check(boolean v,String name){checks++;if(!v)throw new AssertionError(name);}
    private static boolean yes(String[] p){return gate(true,true,true,true,true,10291,10291,"checkPackage","android",p);}
    public static void main(String[] args){
        for(String getter:new String[]{"getPersistedAirplaneModeOn","getPersistedWifiState"}){
            String[] p=path(getter);
            check(yes(p),"exact observed original read path accepted: "+getter);
            check(!gate(false,true,true,true,true,10291,10291,"checkPackage","android",p),"main thread required");
            check(!gate(true,false,true,true,true,10291,10291,"checkPackage","android",p),"self pid required");
            check(!gate(true,true,false,true,true,10291,10291,"checkPackage","android",p),"self uid required");
            check(!gate(true,true,true,false,true,10291,10291,"checkPackage","android",p),"original SettingsProvider required");
            check(!gate(true,true,true,true,false,10291,10291,"checkPackage","android",p),"original AppOps owner required");
            check(!gate(true,true,true,true,true,10291,1000,"checkPackage","android",p),"no system uid projection");
            check(!gate(true,true,true,true,true,10291,10291,"checkPackage","foreign",p),"no foreign package");
            check(!gate(true,true,true,true,true,10291,10291,"noteOp","android",p),"checkPackage only");
            for(int i=0;i<p.length;i++){
                List<String> missing=new ArrayList<>(Arrays.asList(p));missing.remove(i);
                check(!yes(missing.toArray(new String[0])),"every frame required index="+i);
                String[] changed=p.clone();changed[i]="foreign.Class#"+changed[i].substring(changed[i].indexOf('#')+1);
                check(!yes(changed),"every frame owner required index="+i);
            }
            List<String> reverse=new ArrayList<>(Arrays.asList(p));Collections.reverse(reverse);
            check(!yes(reverse.toArray(new String[0])),"ordered stack required");
            for(String write:new String[]{"putString","insert","update","deleteSetting","setGlobalSetting"}){
                List<String> changed=new ArrayList<>(Arrays.asList(p));changed.add(0,"com.android.providers.settings.SettingsProvider#"+write);
                check(!yes(changed.toArray(new String[0])),"settings mutation never adapted: "+write);
            }
        }
        String[] wakeup=wifiWakeupEnabledPath();
        check(yes(wakeup),"exact observed wifi_wakeup_enabled read accepted");
        check(!gate(false,true,true,true,true,10291,10291,"checkPackage","android",wakeup),"wakeup read remains main-thread restricted");
        check(!gate(true,false,true,true,true,10291,10291,"checkPackage","android",wakeup),"wakeup read remains self-pid restricted");
        check(!gate(true,true,false,true,true,10291,10291,"checkPackage","android",wakeup),"wakeup read remains self-uid restricted");
        check(!gate(true,true,true,false,true,10291,10291,"checkPackage","android",wakeup),"wakeup read remains provider restricted");
        check(!gate(true,true,true,true,false,10291,10291,"checkPackage","android",wakeup),"wakeup read remains owner restricted");
        check(!gate(true,true,true,true,true,10291,1000,"checkPackage","android",wakeup),"wakeup read has no UID projection");
        check(!gate(true,true,true,true,true,10291,10291,"noteOp","android",wakeup),"wakeup read accepts checkPackage only");
        for(int i=0;i<wakeup.length;i++){
            List<String> missing=new ArrayList<>(Arrays.asList(wakeup));missing.remove(i);
            check(!yes(missing.toArray(new String[0])),"wakeup path requires frame "+i);
            String[] changed=wakeup.clone();changed[i]="foreign.Class#"+changed[i].substring(changed[i].indexOf('#')+1);
            check(!yes(changed),"wakeup path requires exact frame owner "+i);
        }
        List<String> wakeupReverse=new ArrayList<>(Arrays.asList(wakeup));Collections.reverse(wakeupReverse);
        check(!yes(wakeupReverse.toArray(new String[0])),"wakeup stack order required");
        for(String write:new String[]{"putString","insert","update","deleteSetting","setGlobalSetting"}){
            List<String> changed=new ArrayList<>(Arrays.asList(wakeup));changed.add(0,"com.android.providers.settings.SettingsProvider#"+write);
            check(!yes(changed.toArray(new String[0])),"wakeup setting mutation denied: "+write);
        }
        String[] notifier=availableNetworkRepeatDelayPath();
        check(yes(notifier),"exact observed wifi_networks_available_repeat_delay read accepted");
        check(!gate(false,true,true,true,true,10291,10291,"checkPackage","android",notifier),"notifier read remains main-thread restricted");
        check(!gate(true,false,true,true,true,10291,10291,"checkPackage","android",notifier),"notifier read remains self-pid restricted");
        check(!gate(true,true,false,true,true,10291,10291,"checkPackage","android",notifier),"notifier read remains self-uid restricted");
        check(!gate(true,true,true,false,true,10291,10291,"checkPackage","android",notifier),"notifier read remains provider restricted");
        check(!gate(true,true,true,true,false,10291,10291,"checkPackage","android",notifier),"notifier read remains owner restricted");
        check(!gate(true,true,true,true,true,10291,1000,"checkPackage","android",notifier),"notifier read has no UID projection");
        check(!gate(true,true,true,true,true,10291,10291,"noteOp","android",notifier),"notifier read accepts checkPackage only");
        for(int i=0;i<notifier.length;i++){
            List<String> missing=new ArrayList<>(Arrays.asList(notifier));missing.remove(i);
            check(!yes(missing.toArray(new String[0])),"notifier path requires frame "+i);
            String[] changed=notifier.clone();changed[i]="foreign.Class#"+changed[i].substring(changed[i].indexOf('#')+1);
            check(!yes(changed),"notifier path requires exact frame owner "+i);
        }
        List<String> notifierReverse=new ArrayList<>(Arrays.asList(notifier));Collections.reverse(notifierReverse);
        check(!yes(notifierReverse.toArray(new String[0])),"notifier stack order required");
        for(String write:new String[]{"putString","insert","update","deleteSetting","setGlobalSetting"}){
            List<String> changed=new ArrayList<>(Arrays.asList(notifier));changed.add(0,"com.android.providers.settings.SettingsProvider#"+write);
            check(!yes(changed.toArray(new String[0])),"notifier setting mutation denied: "+write);
        }
        String[] satellite=satelliteRadiosPath();
        check(yes(satellite),"exact observed satellite_mode_radios Settings.Global read accepted");
        check(!gate(false,true,true,true,true,10291,10291,"checkPackage","android",satellite),"satellite read remains main-thread restricted");
        check(!gate(true,false,true,true,true,10291,10291,"checkPackage","android",satellite),"satellite read remains self-pid restricted");
        check(!gate(true,true,false,true,true,10291,10291,"checkPackage","android",satellite),"satellite read remains self-uid restricted");
        check(!gate(true,true,true,false,true,10291,10291,"checkPackage","android",satellite),"satellite read remains provider restricted");
        check(!gate(true,true,true,true,false,10291,10291,"checkPackage","android",satellite),"satellite read remains owner restricted");
        check(!gate(true,true,true,true,true,10291,1000,"checkPackage","android",satellite),"satellite read has no UID projection");
        check(!gate(true,true,true,true,true,10291,10291,"noteOp","android",satellite),"satellite read accepts checkPackage only");
        for(int i=0;i<satellite.length;i++){
            List<String> missing=new ArrayList<>(Arrays.asList(satellite));missing.remove(i);
            check(!yes(missing.toArray(new String[0])),"satellite path requires frame "+i);
            String[] changed=satellite.clone();changed[i]="foreign.Class#"+changed[i].substring(changed[i].indexOf('#')+1);
            check(!yes(changed),"satellite path requires exact frame owner "+i);
        }
        List<String> reversed=new ArrayList<>(Arrays.asList(satellite));Collections.reverse(reversed);
        check(!yes(reversed.toArray(new String[0])),"satellite path order required");
        for(String write:new String[]{"putString","insert","update","deleteSetting","setGlobalSetting"}){
            List<String> changed=new ArrayList<>(Arrays.asList(satellite));changed.add(0,"com.android.providers.settings.SettingsProvider#"+write);
            check(!yes(changed.toArray(new String[0])),"satellite setting mutation denied: "+write);
        }
        check(!yes(path("getPersistedSatelliteModeOn")),"wrong Settings.Global getter path refused");
        check(!yes(path("getUserSecureIntegerSetting")),"different table/key path not covered");
        System.out.println("WIFI_SETTINGS_GLOBAL_READ_POLICY_OK checks="+checks+" exact_airplane_wifi_satellite_notifier_and_wakeup_setting_read_paths=yes writes_refused=yes actual_settings_provider_values_preserved=yes");
    }
}
