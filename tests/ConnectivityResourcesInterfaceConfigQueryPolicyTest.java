package keal.vm.guest;

import java.nio.file.*;
import java.util.*;

/** Pure admission checks replay the boot120 cause chain. No PMS, package,
 * UID, resource values, Intent or Android resolver result is emulated. */
public final class ConnectivityResourcesInterfaceConfigQueryPolicyTest {
    private static int checks;
    private static final String ACTION="com.android.server.connectivity.intent.action.SERVICE_CONNECTIVITY_RESOURCES_APK";
    private static StackTraceElement f(String c,String m){return new StackTraceElement(c,m,"boot120-evidence",1);}
    private static StackTraceElement[] frames(List<String> keys){
        StackTraceElement[] out=new StackTraceElement[keys.size()];for(int i=0;i<out.length;i++){String v=keys.get(i);int n=v.indexOf('#');out[i]=f(v.substring(0,n),v.substring(n+1));}return out;
    }
    private static StackTraceElement[] observedQuery() throws Exception {
        ArrayList<String> keys=new ArrayList<>(Arrays.asList("android.app.ApplicationPackageManager#queryIntentActivitiesAsUser","android.app.ApplicationPackageManager#queryIntentActivities","android.app.ApplicationPackageManager#queryIntentActivities"));
        int services=0,trackers=0,config=0;
        for(String v:Files.readAllLines(Paths.get("tests/fixtures/connectivity-resources-boot120-interface-config.stack"))){v=v.trim();if(v.isEmpty()||v.startsWith("#"))continue;keys.add(v);if(v.equals("com.android.server.SystemServiceManager#startService"))services++;if(v.equals("android.net.connectivity.com.android.server.ethernet.EthernetTracker#<init>"))trackers++;if(v.equals("android.net.connectivity.com.android.server.ethernet.EthernetTracker$Dependencies#getInterfaceConfigFromResource"))config++;}
        check(services==1&&trackers==2&&config==1,"expanded actual failure tail has precise original frame multiplicity");return frames(keys);
    }
    private static boolean q(boolean main,boolean pid,boolean uid,boolean owner,String method,String action,boolean typeNull,long flags,int user,boolean simple,StackTraceElement[] p){return KealBootstrap.ConnectivityResourcesInterfaceConfigQueryGate.permitsShape(main,pid,uid,owner,method,action,typeNull,flags,user,simple,p);}
    private static boolean admit(StackTraceElement[] p){return q(true,true,true,true,"queryIntentActivities",ACTION,true,0x100000L,0,true,p);}
    private static boolean old(StackTraceElement[] p){return KealBootstrap.ConnectivityResourcesQueryGate.permitsShape(true,true,true,true,"queryIntentActivities",ACTION,true,0x100000L,0,true,p);}
    private static void check(boolean v,String reason){checks++;if(!v)throw new AssertionError(reason);}
    private static StackTraceElement[] insert(StackTraceElement[] p,int at,StackTraceElement v){List<StackTraceElement> n=new ArrayList<>(Arrays.asList(p));n.add(at,v);return n.toArray(new StackTraceElement[0]);}
    private static void shape(StackTraceElement[] p){
        check(admit(p),"new exact boot120 second-read stack matches with bytecode query prefix");check(!old(p),"old regex gate remains unchanged and does not admit config");
        for(int mask=0;mask<16;mask++)check(q((mask&1)!=0,(mask&2)!=0,(mask&4)!=0,(mask&8)!=0,"queryIntentActivities",ACTION,true,0x100000L,0,true,p)==(mask==15),"all actual identity/owner facts "+mask);
        for(String method:new String[]{null,"","queryIntentActivitiesAsUser","resolveIntent","getApplicationInfo","setPreferredActivity"})check(!q(true,true,true,true,method,ACTION,true,0x100000L,0,true,p),"wrong method "+method);
        for(String action:new String[]{null,"","wrong.action","com.android.server.wifi.intent.action.SERVICE_WIFI_RESOURCES_APK"})check(!q(true,true,true,true,"queryIntentActivities",action,true,0x100000L,0,true,p),"wrong action "+action);
        for(long flags:new long[]{-1,0,0x10000,0x1c0000,0x100001,0x10000400,Long.MIN_VALUE,Long.MAX_VALUE})check(!q(true,true,true,true,"queryIntentActivities",ACTION,true,flags,0,true,p),"flags exact "+flags);
        for(int user:new int[]{-1,1,10,Integer.MIN_VALUE,Integer.MAX_VALUE})check(!q(true,true,true,true,"queryIntentActivities",ACTION,true,0x100000L,user,true,p),"real user0 only "+user);
        check(!q(true,true,true,true,"queryIntentActivities",ACTION,false,0x100000L,0,true,p),"no resolved MIME");check(!q(true,true,true,true,"queryIntentActivities",ACTION,true,0x100000L,0,false,p),"action-only Intent required");
        check(!admit(null)&&!admit(new StackTraceElement[0]),"missing stack denied");
        check(!KealBootstrap.ConnectivityResourcesInterfaceConfigQueryGate.permits(true,true,true,true,"queryIntentActivities",null,p),"null args denied before Android extraction");check(!KealBootstrap.ConnectivityResourcesInterfaceConfigQueryGate.permits(true,true,true,true,"queryIntentActivities",new Object[0],p),"short args denied before Android extraction");
    }
    private static void stacks(StackTraceElement[] actual){
        int end=0;for(int i=0;i<actual.length;i++)if(actual[i].getClassName().equals("com.android.server.SystemServer")&&actual[i].getMethodName().equals("startOtherServices"))end=i;
        StackTraceElement[] p=Arrays.copyOfRange(actual,0,end+1);check(admit(p),"precise stable interval matches");
        for(int i=0;i<p.length;i++){
            // Constructor reflection is bytecode plumbing accepted by the
            // common read-stack checker, not a package visibility admission.
            if(!p[i].getClassName().equals("java.lang.reflect.Constructor")){
                List<StackTraceElement> n=new ArrayList<>(Arrays.asList(p));n.remove(i);check(!admit(n.toArray(new StackTraceElement[0])),"required frame "+i);
                StackTraceElement[] v=p.clone();v[i]=f("foreign.Owner",p[i].getMethodName());check(!admit(v),"exact owner "+i);v=p.clone();v[i]=f(p[i].getClassName(),"foreignMethod");check(!admit(v),"exact method "+i);
            }
            StackTraceElement[] v=p.clone();v[i]=null;check(!admit(v),"null frame "+i);
            if(i>0)check(!admit(insert(p,i,f("foreign.Callback","read"))),"no foreign callback in ordered interval "+i);
            if(i+1<p.length&&!p[i].getClassName().equals("java.lang.reflect.Constructor")&&!p[i+1].getClassName().equals("java.lang.reflect.Constructor")&&!(p[i].getClassName()+"#"+p[i].getMethodName()).equals(p[i+1].getClassName()+"#"+p[i+1].getMethodName())){v=p.clone();v[i]=p[i+1];v[i+1]=p[i];check(!admit(v),"adjacent exact order "+i);}
        }
        List<StackTraceElement> rev=new ArrayList<>(Arrays.asList(p));Collections.reverse(rev);check(!admit(rev.toArray(new StackTraceElement[0])),"reversed stack refused");
        for(String method:new String[]{"getInterfaceRegexFromResource","getTestResources","getInterfaceConfig","setInterfaceConfig","getEthernetStateFromResource"}){
            StackTraceElement[] v=p.clone();for(int i=0;i<v.length;i++)if(v[i].getClassName().equals("android.net.connectivity.com.android.server.ethernet.EthernetTracker$Dependencies"))v[i]=f(v[i].getClassName(),method);
            check(!admit(v),"not a Dependencies wildcard "+method);if(method.equals("getInterfaceRegexFromResource"))check(old(v),"old verified regex admission still handles only regex");
        }
        String[] owners={"android.app.ApplicationPackageManager","android.app.ContextImpl","android.content.pm.IPackageManager$Stub$Proxy","com.android.server.pm.PackageManagerService","com.android.server.pm.ComputerEngine","com.android.server.pm.IPackageManagerBase","com.android.providers.settings.SettingsProvider","com.android.providers.settings.SettingsProvider$SettingsRegistry","com.android.providers.settings.SettingsState","android.provider.Settings$Global","android.provider.Settings$Secure","android.net.connectivity.com.android.server.ethernet.EthernetTracker","android.net.connectivity.com.android.server.ethernet.EthernetTracker$Dependencies","android.net.connectivity.com.android.server.ethernet.EthernetService"};
        for(String owner:owners)for(String method:new String[]{"insert","update","deleteSetting","mutateSettings","setState","putString","installPackage","grantPermission","revokePermission","removePackage"})for(int at:new int[]{0,4,p.length})check(!admit(insert(p,at,f(owner,method))),"mutation denied anywhere "+owner+"#"+method+"/"+at);
    }
    public static void main(String[] args) throws Exception {StackTraceElement[] p=observedQuery();shape(p);stacks(p);System.out.println("CONNECTIVITY_INTERFACE_CONFIG_QUERY_POLICY_OK checks="+checks+" boot120_actual_second_read_tail=yes exact_query_only=yes previous_gates_unchanged=yes no_new_context_visibility_admission=yes Android_PMS_not_emulated=yes");}
}
