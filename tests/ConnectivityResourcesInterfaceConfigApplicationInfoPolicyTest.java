package keal.vm.guest;

import java.io.IOException;
import java.lang.reflect.*;
import java.nio.file.*;
import java.util.*;
import java.util.concurrent.*;
import java.util.concurrent.atomic.AtomicInteger;

/** Tests admission + generic proxy/slot lifecycle. No Android ApplicationInfo,
 * UID model, package state or PMS result is mocked/constructed by this suite. */
public final class ConnectivityResourcesInterfaceConfigApplicationInfoPolicyTest {
    private static int checks;
    private static final String PKG="com.android.connectivity.resources";
    private static StackTraceElement f(String c,String m){return new StackTraceElement(c,m,"observed-boot121",1);}
    private static StackTraceElement[] observed() throws Exception {
        ArrayList<StackTraceElement> out=new ArrayList<>();
        for(String line:Files.readAllLines(Paths.get("tests/fixtures/connectivity-resources-boot121-interface-config-context.stack"))){
            line=line.trim();if(line.isEmpty()||line.startsWith("#"))continue;int n=line.indexOf('#');out.add(f(line.substring(0,n),line.substring(n+1)));
        }
        return out.toArray(new StackTraceElement[0]);
    }
    private static Object[] args(){return new Object[]{PKG,Long.valueOf(0x10000400L),Integer.valueOf(0)};}
    private static boolean gate(boolean main,boolean pid,boolean uid,boolean owner,String method,Object[] args,StackTraceElement[] p){
        return KealBootstrap.ConnectivityResourcesInterfaceConfigApplicationInfoReadGate.permits(main,pid,uid,owner,method,args,p);
    }
    private static boolean gate(StackTraceElement[] p){return gate(true,true,true,true,"getApplicationInfo",args(),p);}
    private static boolean scoped(int mask,int caller,int expected,int user,String method,Object[] a,StackTraceElement[] p){
        return KealBootstrap.ConnectivityResourcesInterfaceConfigScopedVisibilityGate.permits((mask&1)!=0,(mask&2)!=0,(mask&4)!=0,
                (mask&8)!=0,(mask&16)!=0,(mask&32)!=0,(mask&64)!=0,(mask&128)!=0,method,caller,expected,user,"getApplicationInfo",a,p);
    }
    private static StackTraceElement[] insert(StackTraceElement[] p,int at,StackTraceElement v){
        ArrayList<StackTraceElement> out=new ArrayList<>(Arrays.asList(p));out.add(at,v);return out.toArray(new StackTraceElement[0]);
    }
    private static void check(boolean v,String name){checks++;if(!v)throw new AssertionError(name);}
    private static boolean rejected(Object[] a,StackTraceElement[] p){return !gate(true,true,true,true,"getApplicationInfo",a,p);}
    private static void requestPolicy(StackTraceElement[] full){
        check(gate(full),"full real boot121 config caller stack matches");
        for(int mask=0;mask<16;mask++)check(gate((mask&1)!=0,(mask&2)!=0,(mask&4)!=0,(mask&8)!=0,"getApplicationInfo",args(),full)==(mask==15),"all actual identity facts required "+mask);
        for(String method:new String[]{null,"","getPackageInfo","getApplicationInfoAsUser","queryIntentActivities","setApplicationEnabledSetting"})check(!gate(true,true,true,true,method,args(),full),"exact getter method "+method);
        check(rejected(null,full),"null args");check(rejected(new Object[0],full),"empty args");check(rejected(new Object[2],full),"short args");check(rejected(new Object[]{PKG,0x10000400L,0,"extra"},full),"extra args");
        for(Object pkg:new Object[]{null,"","android","com.android.wifi.resources",PKG+".foreign",Integer.valueOf(10058)})check(rejected(new Object[]{pkg,0x10000400L,0},full),"wrong package/type "+pkg);
        for(Object flags:new Object[]{null,Integer.valueOf(0x10000400),Double.valueOf(268436480),Long.valueOf(0),Long.valueOf(-1),Long.valueOf(0x100000),Long.valueOf(0x10000401),Long.valueOf(0x40000400),Long.valueOf(Long.MIN_VALUE),Long.valueOf(Long.MAX_VALUE)})check(rejected(new Object[]{PKG,flags,0},full),"flags must be observed Long "+flags);
        for(Object user:new Object[]{null,Long.valueOf(0),Double.valueOf(0),Integer.valueOf(-1),Integer.valueOf(1),Integer.valueOf(10),Integer.valueOf(Integer.MAX_VALUE)})check(rejected(new Object[]{PKG,0x10000400L,user},full),"user0 must be Integer "+user);
        check(!gate(null)&&!gate(new StackTraceElement[0]),"missing stack denied");
        int from=0,to=0;for(int i=0;i<full.length;i++){if(full[i].getClassName().equals("android.content.pm.PackageManager")&&full[i].getMethodName().equals("getApplicationInfoAsUserUncached"))from=i;if(full[i].getClassName().equals("com.android.server.SystemServer")&&full[i].getMethodName().equals("startOtherServices"))to=i;}
        StackTraceElement[] exact=Arrays.copyOfRange(full,from,to+1);check(gate(exact),"exact stable interval from observed caller");
        for(int i=0;i<exact.length;i++){
            List<StackTraceElement> missing=new ArrayList<>(Arrays.asList(exact));missing.remove(i);check(!gate(missing.toArray(new StackTraceElement[0])),"required frame "+i);
            StackTraceElement[] c=exact.clone();c[i]=f("foreign.Owner",exact[i].getMethodName());check(!gate(c),"required frame owner "+i);
            c=exact.clone();c[i]=f(exact[i].getClassName(),"foreignRead");check(!gate(c),"required frame method "+i);
            c=exact.clone();c[i]=null;check(!gate(c),"null frame "+i);
            if(i>0){check(!gate(insert(exact,i,f("foreign.Callback","run"))),"foreign callback in read interval "+i);}
            if(i+1<exact.length&&!(exact[i].getClassName()+"#"+exact[i].getMethodName()).equals(exact[i+1].getClassName()+"#"+exact[i+1].getMethodName())){
                c=exact.clone();c[i]=exact[i+1];c[i+1]=exact[i];check(!gate(c),"required adjacent order "+i);
            }
        }
        List<StackTraceElement> reversed=new ArrayList<>(Arrays.asList(exact));Collections.reverse(reversed);check(!gate(reversed.toArray(new StackTraceElement[0])),"reversed stack");
        String[] owners={"android.app.ApplicationPackageManager","android.app.ContextImpl","android.content.pm.IPackageManager$Stub$Proxy","android.content.pm.PackageManager","com.android.server.pm.PackageManagerService","com.android.server.pm.ComputerEngine","com.android.server.pm.IPackageManagerBase","com.android.providers.settings.SettingsProvider","com.android.providers.settings.SettingsProvider$SettingsRegistry","com.android.providers.settings.SettingsState","android.provider.Settings$Global","android.provider.Settings$Secure","android.net.connectivity.com.android.server.ethernet.EthernetTracker","android.net.connectivity.com.android.server.ethernet.EthernetTracker$Dependencies","android.net.connectivity.com.android.server.ethernet.EthernetService"};
        String[] writes={"insert","update","deleteSetting","mutateSetting","setApplicationEnabledSetting","putString","installPackage","grantPermission","revokePermission","removePackage"};
        for(String owner:owners)for(String method:writes)for(int at:new int[]{0,4,exact.length})check(!gate(insert(exact,at,f(owner,method))),"mutation rejected anywhere "+owner+"#"+method+"/"+at);
        StackTraceElement[] other=exact.clone();other[9]=f("android.net.wifi.WifiContext","getResourcesApkContext");check(!gate(other),"Wifi context cannot use Connectivity gate");
        check(!gate(insert(exact,9,f("android.net.connectivity.com.android.net.module.util.DeviceConfigUtils","getConnectivityResourcesPackageName"))),"discovery already returned, not on context stack");
    }
    private static void scopedPolicy(StackTraceElement[] full){
        for(int mask=0;mask<256;mask++)check(scoped(mask,10291,10291,0,"shouldFilterApplication",args(),full)==(mask==255),"all lock/owner/target/self facts required "+mask);
        for(int caller:new int[]{-1,0,1000,10058,10290,10292,Integer.MAX_VALUE})check(!scoped(255,caller,10291,0,"shouldFilterApplication",args(),full),"foreign caller "+caller);
        check(!scoped(255,10291,1000,0,"shouldFilterApplication",args(),full),"no expected UID projection");check(!scoped(255,0,0,0,"shouldFilterApplication",args(),full),"no absent actual UID");
        for(int user:new int[]{-1,1,10,Integer.MAX_VALUE})check(!scoped(255,10291,10291,user,"shouldFilterApplication",args(),full),"wrong filter user");
        for(String m:new String[]{null,"","shouldFilterApplicationInternal","getApplicationInfo","canQueryPackage"})check(!scoped(255,10291,10291,0,m,args(),full),"wrong filter method "+m);
        check(!scoped(255,10291,10291,0,"shouldFilterApplication",new Object[]{"android",0x10000400L,0},full),"nested original request still exact");
        check(!KealBootstrap.ConnectivityResourcesInterfaceConfigScopedVisibilityGate.permits(true,true,true,true,true,true,true,true,"shouldFilterApplication",10291,10291,0,"getPackageInfo",args(),full),"nested getter method still exact");
    }
    /** Mechanical fixture ONLY: not an Android package manager or filter model. */
    public interface GenericFilterFixture {
        boolean shouldFilterApplication(Object request);
        int untouchedRead();
        void originalFailure() throws IOException;
    }
    public static final class GenericFilterOriginal implements GenericFilterFixture {
        final AtomicInteger calls=new AtomicInteger();final IOException failure=new IOException("original-fixture-failure");
        public boolean shouldFilterApplication(Object request){calls.incrementAndGet();return true;}
        public int untouchedRead(){return 73;}
        public void originalFailure() throws IOException{throw failure;}
    }
    public static final class Slot {public Object value;Slot(Object value){this.value=value;}}
    private static void scopedMechanics() throws Exception {
        GenericFilterOriginal original=new GenericFilterOriginal();Object token=new Object();
        KealBootstrap.ConnectivityResourcesScopedFilter handler=new KealBootstrap.ConnectivityResourcesScopedFilter(original,(m,a)->a!=null&&a.length==1&&a[0]==token);
        GenericFilterFixture adapter=(GenericFilterFixture)Proxy.newProxyInstance(GenericFilterFixture.class.getClassLoader(),new Class<?>[]{GenericFilterFixture.class},handler);
        check(adapter.shouldFilterApplication(new Object()),"nonmatching read delegates original");
        check(!adapter.shouldFilterApplication(token),"one matching read admitted");check(adapter.shouldFilterApplication(token),"second matching read delegates, no reusable exception");
        check(handler.admissions.get()==1&&original.calls.get()==2,"admission and real delegate counts");
        check(adapter.untouchedRead()==73,"other result returned by original");
        try{adapter.originalFailure();check(false,"original exception must propagate");}catch(IOException expected){check(expected==original.failure,"original cause preserved");}
        check(adapter.equals(adapter)&&!adapter.equals(original),"proxy object identity");check(adapter.hashCode()==System.identityHashCode(adapter),"identity hash");check(adapter.toString().contains("ConnectivityApplicationInfoRead"),"recognisable owned scoped handler");
        check(Proxy.getInvocationHandler(adapter) instanceof KealBootstrap.ConnectivityResourcesScopedFilter,"installer recognises owned temporary handler without expanding policy");
        GenericFilterOriginal concurrentOriginal=new GenericFilterOriginal();KealBootstrap.ConnectivityResourcesScopedFilter once=new KealBootstrap.ConnectivityResourcesScopedFilter(concurrentOriginal,(m,a)->true);
        GenericFilterFixture concurrent=(GenericFilterFixture)Proxy.newProxyInstance(GenericFilterFixture.class.getClassLoader(),new Class<?>[]{GenericFilterFixture.class},once);
        CountDownLatch start=new CountDownLatch(1);List<Boolean> values=Collections.synchronizedList(new ArrayList<Boolean>());ArrayList<Thread> threads=new ArrayList<>();
        for(int i=0;i<8;i++){Thread t=new Thread(()->{try{start.await();values.add(concurrent.shouldFilterApplication(token));}catch(InterruptedException e){throw new AssertionError(e);}});threads.add(t);t.start();}
        start.countDown();for(Thread t:threads)t.join();check(Collections.frequency(values,Boolean.FALSE)==1&&once.admissions.get()==1&&concurrentOriginal.calls.get()==7,"atomic single admission under concurrency");
        Field field=Slot.class.getField("value");Object old=new Object(),scoped=new Object(),answer=new Object();Slot slot=new Slot(old);
        Object got=KealBootstrap.ConnectivityResourcesScopedSlotRead.invoke(field,slot,old,scoped,()->{check(slot.value==scoped,"slot borrowed only during call");return answer;});check(got==answer&&slot.value==old,"original result and original slot restored");
        IOException readFailure=new IOException("read-failed");
        try{KealBootstrap.ConnectivityResourcesScopedSlotRead.invoke(field,slot,old,scoped,()->{throw readFailure;});check(false,"read failure expected");}catch(IOException expected){check(expected==readFailure&&slot.value==old,"finally restore after original read exception");}
        Object foreign=new Object();
        try{KealBootstrap.ConnectivityResourcesScopedSlotRead.invoke(field,slot,foreign,scoped,()->{check(false,"must not execute on wrong owner");return null;});check(false,"wrong owner rejected");}catch(IOException expected){check(slot.value==old,"foreign owner refused before any mutation");}
        try{KealBootstrap.ConnectivityResourcesScopedSlotRead.invoke(field,slot,old,scoped,()->{slot.value=foreign;return answer;});check(false,"foreign replacement detected");}catch(IOException expected){check(slot.value==foreign,"foreign replacement never overwritten in finally");}
        boolean invalid=false;try{new KealBootstrap.ConnectivityResourcesScopedFilter(null,(m,a)->true);}catch(IllegalArgumentException expected){invalid=true;}check(invalid,"null original filter denied");
    }
    public static void main(String[] args) throws Exception {
        StackTraceElement[] full=observed();requestPolicy(full);scopedPolicy(full);scopedMechanics();
        check(!KealBootstrap.ConnectivityResourcesApplicationInfoReadGate.permits(true,true,true,true,"getApplicationInfo",args(),full),"old regex gate remains independent and denies config");
        StackTraceElement[] regex=full.clone();for(int i=0;i<regex.length;i++)if(regex[i].getClassName().equals("android.net.connectivity.com.android.server.ethernet.EthernetTracker$Dependencies"))regex[i]=f(regex[i].getClassName(),"getInterfaceRegexFromResource");
        check(!gate(regex),"new config gate cannot admit regex");check(KealBootstrap.ConnectivityResourcesApplicationInfoReadGate.permits(true,true,true,true,"getApplicationInfo",args(),regex),"original regex gate still admits original site");
        check(!scoped(255,10291,10291,0,"shouldFilterApplication",args(),regex),"scoped config filter also denies other read site");
        System.out.println("CONNECTIVITY_INTERFACE_CONFIG_APPLICATION_INFO_POLICY_OK checks="+checks+" observed_exact_context_read=yes original_getter_no_ApplicationInfo_injection=yes scoped_once_restore_and_failure_delegation=yes Android_PMS_not_mocked=yes");
    }
}
