package keal.vm.guest;

import java.io.File;
import java.io.IOException;
import java.nio.file.*;
import java.util.*;
import java.util.stream.Stream;

/** JVM checks of the admission predicate, diagnostic-only context recognizer,
 * and backing-path validation. No Android Intent, ResolveInfo, PMS, resource or
 * package state is emulated. Actual Android argument extraction and reflective
 * PMS calls still require a separately authorised guest run. */
public final class ConnectivityResourcesPolicyTest {
    private static int checks;
    private static final String ACTION="com.android.server.connectivity.intent.action.SERVICE_CONNECTIVITY_RESOURCES_APK";
    private static final String PKG="com.android.connectivity.resources";
    private static StackTraceElement f(String c,String m){return new StackTraceElement(c,m,"ConnectivityResources.java",1);}
    private static StackTraceElement[] frames(String... keys){
        StackTraceElement[] out=new StackTraceElement[keys.length];
        for(int i=0;i<keys.length;i++){int n=keys[i].indexOf('#');out[i]=f(keys[i].substring(0,n),keys[i].substring(n+1));}
        return out;
    }
    private static final String[] TAIL={
        "android.net.connectivity.com.android.server.connectivity.ConnectivityResources#getResourcesContext",
        "android.net.connectivity.com.android.server.connectivity.ConnectivityResources#get",
        "android.net.connectivity.com.android.server.ethernet.EthernetTracker$Dependencies#getInterfaceRegexFromResource",
        "android.net.connectivity.com.android.server.ethernet.EthernetTracker#<init>",
        "android.net.connectivity.com.android.server.ethernet.EthernetTracker#<init>",
        "android.net.connectivity.com.android.server.ethernet.EthernetService#create",
        "com.android.server.ConnectivityServiceInitializer#createEthernetService",
        "com.android.server.ConnectivityServiceInitializer#<init>",
        "com.android.server.SystemServiceManager#startService",
        "com.android.server.SystemServiceManager#startServiceFromJar",
        "com.android.server.SystemServer#startOtherServices"};
    private static StackTraceElement[] path(String... prefix){
        ArrayList<String> out=new ArrayList<>(Arrays.asList(prefix));out.addAll(Arrays.asList(TAIL));
        return frames(out.toArray(new String[0]));
    }
    private static StackTraceElement[] queryFrames(){return path(
        "android.app.ApplicationPackageManager#queryIntentActivitiesAsUser",
        "android.app.ApplicationPackageManager#queryIntentActivities",
        "android.app.ApplicationPackageManager#queryIntentActivities",
        "android.net.connectivity.com.android.net.module.util.DeviceConfigUtils#getConnectivityResourcesPackageName");}
    private static StackTraceElement[] contextFrames(){return path(
        "android.content.pm.PackageManager#getApplicationInfoAsUserUncached",
        "android.app.ActivityThread#getPackageInfo",
        "android.app.ContextImpl#createPackageContextAsUser",
        "android.app.ContextImpl#createPackageContext");}
    private static StackTraceElement[] insert(StackTraceElement[] p,int at,StackTraceElement frame){
        ArrayList<StackTraceElement> out=new ArrayList<>(Arrays.asList(p));out.add(at,frame);return out.toArray(new StackTraceElement[0]);
    }
    private static boolean q(boolean main,boolean pid,boolean uid,boolean owner,String method,String action,boolean typeNull,long flags,int user,boolean simple,StackTraceElement[] frames){
        return KealBootstrap.ConnectivityResourcesQueryGate.permitsShape(main,pid,uid,owner,method,action,typeNull,flags,user,simple,frames);
    }
    private static boolean query(StackTraceElement[] frames){return q(true,true,true,true,"queryIntentActivities",ACTION,true,0x100000L,0,true,frames);}
    private static boolean c(boolean main,boolean pid,boolean uid,boolean computer,boolean absent,String method,int caller,int expected,int user,String pkg,StackTraceElement[] frames){
        return KealBootstrap.ConnectivityResourcesPackageContextTrace.matches(main,pid,uid,computer,absent,method,caller,expected,user,pkg,frames);
    }
    private static boolean contextTrace(StackTraceElement[] frames){return c(true,true,true,true,true,"shouldFilterApplication",10291,10291,0,PKG,frames);}
    private static void check(boolean value,String name){checks++;if(!value)throw new AssertionError(name);}
    private static void checkStack(StackTraceElement[] p,boolean query){
        for(int i=0;i<p.length;i++){
            ArrayList<StackTraceElement> missing=new ArrayList<>(Arrays.asList(p));missing.remove(i);
            StackTraceElement[] removed=missing.toArray(new StackTraceElement[0]);
            check(!(query?query(removed):contextTrace(removed)),"every frame required "+query+"/"+i);
            StackTraceElement[] foreign=p.clone();foreign[i]=f("foreign.Owner",p[i].getMethodName());
            check(!(query?query(foreign):contextTrace(foreign)),"every owner required "+query+"/"+i);
            StackTraceElement[] method=p.clone();method[i]=f(p[i].getClassName(),"foreignMethod");
            check(!(query?query(method):contextTrace(method)),"every method required "+query+"/"+i);
            StackTraceElement[] nullFrame=p.clone();nullFrame[i]=null;
            check(!(query?query(nullFrame):contextTrace(nullFrame)),"null frame refused "+query+"/"+i);
            if(i+1<p.length&&!p[i].getClassName().concat("#").concat(p[i].getMethodName()).equals(p[i+1].getClassName()+"#"+p[i+1].getMethodName())){
                StackTraceElement[] swapped=p.clone();swapped[i]=p[i+1];swapped[i+1]=p[i];
                check(!(query?query(swapped):contextTrace(swapped)),"adjacent order required "+query+"/"+i);
            }
        }
        ArrayList<StackTraceElement> reverse=new ArrayList<>(Arrays.asList(p));Collections.reverse(reverse);
        StackTraceElement[] reversed=reverse.toArray(new StackTraceElement[0]);
        check(!(query?query(reversed):contextTrace(reversed)),"reversed stack refused "+query);
    }
    private static void queryPolicy(){
        StackTraceElement[] p=queryFrames();check(query(p),"exact observed constructor query shape");
        for(int mask=0;mask<16;mask++)check(q((mask&1)!=0,(mask&2)!=0,(mask&4)!=0,(mask&8)!=0,"queryIntentActivities",ACTION,true,0x100000L,0,true,p)==(mask==15),"every runtime identity required "+mask);
        for(String method:new String[]{null,"","queryIntentActivitiesAsUser","resolveIntent","getApplicationInfo","addPreferredActivity"})
            check(!q(true,true,true,true,method,ACTION,true,0x100000L,0,true,p),"wrong query method "+method);
        for(String action:new String[]{null,"","wrong.action","com.android.server.wifi.intent.action.SERVICE_WIFI_RESOURCES_APK"})
            check(!q(true,true,true,true,"queryIntentActivities",action,true,0x100000L,0,true,p),"wrong action "+action);
        for(long flags:new long[]{-1L,0L,0x10000L,0x110000L,0x1c0000L,0x100001L,Long.MIN_VALUE,Long.MAX_VALUE})
            check(!q(true,true,true,true,"queryIntentActivities",ACTION,true,flags,0,true,p),"public flags cannot be broadened "+flags);
        for(int user:new int[]{-1,1,10,Integer.MIN_VALUE,Integer.MAX_VALUE})
            check(!q(true,true,true,true,"queryIntentActivities",ACTION,true,0x100000L,user,true,p),"user0 required "+user);
        check(!q(true,true,true,true,"queryIntentActivities",ACTION,false,0x100000L,0,true,p),"resolved MIME type refused");
        check(!q(true,true,true,true,"queryIntentActivities",ACTION,true,0x100000L,0,false,p),"non-action-only Intent projection refused");
        check(!query(null)&&!query(new StackTraceElement[0]),"null/empty stack refused");
        check(!KealBootstrap.ConnectivityResourcesQueryGate.permits(true,true,true,true,"queryIntentActivities",null,p),"null argument array denied before Android extraction");
        check(!KealBootstrap.ConnectivityResourcesQueryGate.permits(true,true,true,true,"queryIntentActivities",new Object[0],p),"short argument array denied before Android extraction");
        check(!KealBootstrap.ConnectivityResourcesQueryGate.permits(false,true,true,true,"queryIntentActivities",new Object[4],p),"identity denial does not touch Android objects");
        checkStack(p,true);
        for(int i=1;i<p.length;i++){
            check(!query(insert(p,i,f("foreign.Callback","read"))),"foreign callback inside constructor chain "+i);
            check(!query(insert(p,i,f("android.net.connectivity.com.android.server.connectivity.ConnectivityResources","getTestResources"))),"unobserved same-class callback "+i);
        }
        int service=0;while(!p[service].getClassName().equals("com.android.server.SystemServiceManager"))service++;
        StackTraceElement[] reflection=insert(p,service,f("java.lang.reflect.Constructor","newInstance"));
        reflection=insert(reflection,service,f("java.lang.reflect.Constructor","newInstance0"));
        check(query(reflection),"observed constructor reflection permitted only before startService");
        check(!query(insert(p,2,f("java.lang.reflect.Constructor","newInstance"))),"reflection cannot be inserted into resource read");
        check(query(insert(p,2,f("android.app.ApplicationPackageManager","queryIntentActivities"))),"read-only overload repeat");
    }
    private static void observedBoot118Replay() throws IOException {
        // This fixture is the real failure tail, with Java's shared "... N more"
        // suffixes expanded. Only the PM overload prefix is bytecode-derived.
        ArrayList<String> keys=new ArrayList<>();
        keys.add("android.app.ApplicationPackageManager#queryIntentActivitiesAsUser");
        keys.add("android.app.ApplicationPackageManager#queryIntentActivities");
        keys.add("android.app.ApplicationPackageManager#queryIntentActivities");
        int services=0,trackers=0;
        for(String line:Files.readAllLines(Paths.get("tests/fixtures/connectivity-resources-boot118.stack"))){
            line=line.trim();if(line.isEmpty()||line.startsWith("#"))continue;
            if(line.equals("com.android.server.SystemServiceManager#startService"))services++;
            if(line.equals("android.net.connectivity.com.android.server.ethernet.EthernetTracker#<init>"))trackers++;
            keys.add(line);
        }
        check(services==1&&trackers==2,"real boot118 has one startService and two EthernetTracker constructors");
        check(query(frames(keys.toArray(new String[0]))),"observed exception tail plus verified PM prefix must match");
    }
    private static void contextTracePolicy(){
        StackTraceElement[] p=contextFrames();check(contextTrace(p),"bytecode context template recognised; NOT a visibility admission");
        for(int mask=0;mask<32;mask++)check(c((mask&1)!=0,(mask&2)!=0,(mask&4)!=0,(mask&8)!=0,(mask&16)!=0,"shouldFilterApplication",10291,10291,0,PKG,p)==(mask==31),"every trace identity required "+mask);
        for(int caller:new int[]{-1,0,1000,10067,10290,10292,Integer.MAX_VALUE})check(!c(true,true,true,true,true,"shouldFilterApplication",caller,10291,0,PKG,p),"trace foreign caller UID "+caller);
        check(!c(true,true,true,true,true,"shouldFilterApplication",10291,1000,0,PKG,p),"system UID cannot replace actual UID");
        check(!c(true,true,true,true,true,"shouldFilterApplication",0,0,0,PKG,p),"missing expected identity refused");
        for(int user:new int[]{-1,1,10,Integer.MAX_VALUE})check(!c(true,true,true,true,true,"shouldFilterApplication",10291,10291,user,PKG,p),"trace user0 required");
        for(String pkg:new String[]{null,"","android","com.android.wifi.resources",PKG+".foreign"})check(!c(true,true,true,true,true,"shouldFilterApplication",10291,10291,0,pkg,p),"trace exact package "+pkg);
        for(String method:new String[]{null,"","getApplicationInfo","queryIntentActivities"})check(!c(true,true,true,true,true,method,10291,10291,0,PKG,p),"trace method "+method);
        check(!contextTrace(null)&&!contextTrace(new StackTraceElement[0]),"null/empty trace refused");
        checkStack(p,false);
        StackTraceElement[] wrong=p.clone();wrong[5]=f("android.net.connectivity.com.android.net.module.util.DeviceConfigUtils","getConnectivityResourcesPackageName");
        check(!contextTrace(wrong),"already-returned discovery cannot replace live context frame");
        check(contextTrace(insert(p,1,f("android.app.PropertyInvalidatedCache","query"))),"cache plumbing may be logged; original result still delegated");
    }
    private static void mutations(){
        String[] owners={"android.app.ApplicationPackageManager","android.app.ContextImpl","android.content.Context","android.content.ContextWrapper", "com.android.server.pm.PackageManagerService","com.android.server.pm.ComputerEngine","com.android.providers.settings.SettingsProvider","com.android.providers.settings.SettingsState","android.provider.Settings$Global","android.provider.Settings$Secure"};
        String[] methods={"insert","update","deleteSetting","mutateSettingLocked","setGlobalSetting","putString","installPackage","grantPermission","revokePermission","removePackage"};
        StackTraceElement[] q=queryFrames(),c=contextFrames();
        for(String owner:owners)for(String method:methods){
            for(int at:new int[]{0,2,q.length})check(!query(insert(q,at,f(owner,method))),"mutation query refused "+owner+"#"+method+" at "+at);
            for(int at:new int[]{0,2,c.length})check(!contextTrace(insert(c,at,f(owner,method))),"mutation trace refused "+owner+"#"+method+" at "+at);
        }
    }
    private static void rejectsPath(File root,String path,String reason){
        boolean denied=false;try{KealBootstrap.ConnectivityResourcesSourcePath.verifiedSource(root,path);}catch(IOException expected){denied=true;}
        check(denied,"source path rejected: "+reason);
    }
    private static void backingPaths() throws Exception {
        Path fixture=Files.createTempDirectory("keal-connectivity-path-policy-");
        try {
            Path root=Files.createDirectory(fixture.resolve("root"));
            Path apex=Files.createDirectories(root.resolve("apex/com.android.tethering/priv-app"));
            Path source=Files.createDirectories(apex.resolve("resource-fixture")).resolve("resource-file.fixture");
            Files.write(source,new byte[]{1});
            check(KealBootstrap.ConnectivityResourcesSourcePath.verifiedSource(root.toFile(),source.toString()).toPath().equals(source.toRealPath()),"regular original backing file under exact APEX");
            rejectsPath(null,source.toString(),"null root");rejectsPath(root.toFile(),null,"null source");
            rejectsPath(root.toFile(),"apex/com.android.tethering/priv-app/resource-file.fixture","relative path");
            rejectsPath(root.toFile(),source.resolveSibling("missing.fixture").toString(),"nonexistent file");
            rejectsPath(root.toFile(),source.getParent().toString(),"directory");rejectsPath(root.toFile(),apex.toString(),"APEX directory");
            rejectsPath(root.toFile(),source.getParent().resolve("../resource-fixture/resource-file.fixture").toString(),"dot traversal");
            Path outside=Files.write(fixture.resolve("outside.fixture"),new byte[]{2});rejectsPath(root.toFile(),outside.toString(),"outside guest");
            Path wifi=Files.createDirectories(root.resolve("apex/com.android.wifi/priv-app")).resolve("resource.fixture");Files.write(wifi,new byte[]{3});rejectsPath(root.toFile(),wifi.toString(),"wrong APEX");
            Path sibling=Files.createDirectories(root.resolve("apex/com.android.tethering/priv-app-foreign")).resolve("resource.fixture");Files.write(sibling,new byte[]{4});rejectsPath(root.toFile(),sibling.toString(),"sibling-prefix collision");
            Path fileLink=apex.resolve("linked.fixture");Files.createSymbolicLink(fileLink,source);rejectsPath(root.toFile(),fileLink.toString(),"file symlink erased by canonicalisation");
            Path dirLink=apex.resolve("linked-dir");Files.createSymbolicLink(dirLink,source.getParent());rejectsPath(root.toFile(),dirLink.resolve(source.getFileName()).toString(),"ancestor symlink within APEX");
            Path escape=apex.resolve("outside-link.fixture");Files.createSymbolicLink(escape,outside);rejectsPath(root.toFile(),escape.toString(),"symlink outside APEX");
        } finally {
            // This newly created policy fixture only; never a guest data root.
            try(Stream<Path> paths=Files.walk(fixture)){Path[] entries=paths.sorted(Comparator.reverseOrder()).toArray(Path[]::new);for(Path p:entries)Files.delete(p);}
        }
    }
    public static void main(String[] args) throws Exception {
        queryPolicy();observedBoot118Replay();contextTracePolicy();mutations();backingPaths();
        System.out.println("CONNECTIVITY_RESOURCES_POLICY_OK checks="+checks+" query_exact_ordered_read_only=yes context_trace_only_no_visibility_exception=yes backing_path_symlink_and_escape_guards=yes Android_runtime_PMS_not_emulated=yes");
    }
}
