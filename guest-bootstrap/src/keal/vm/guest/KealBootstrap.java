package keal.vm.guest;

import android.os.Binder;
import android.os.IBinder;
import android.os.Parcel;
import android.os.Parcelable;
import android.os.RemoteException;
import java.io.*;
import java.lang.reflect.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.security.MessageDigest;
import java.util.*;
import org.json.*;

/** Original KealVM bootstrap. Real Binder metadata service, then REAL SystemServer.
 * It is not apexd's privileged mount/update daemon and never claims those operations. */
public final class KealBootstrap {
    private static ApexCatalog service;
    private static volatile Object internalRoleFilterClient;
    private static volatile android.content.pm.ApplicationInfo wifiResourcesApplicationInfo;
    private static volatile Object wifiTelephonyAppOpsAdapter;
    private static volatile boolean wifiQueryDiagnosticPrinted;
    private static volatile int wifiFilterCandidateDiagnosticCount;
    private static volatile int connectivityContextDiagnosticCount;
    private static volatile boolean wifiStateDiagnosticPrinted;
    private static native int nativePrivateBinderStatus();
    private static native int nativeInstallBpfMapFallback(Class<?> bpfMapClass);
    private static void requirePrivateBinderTransport(String phase) throws IOException {
        int error=nativePrivateBinderStatus();
        if(error!=0){
            System.err.println("KealVM_PRIVATE_TRANSPORT_UNHEALTHY phase="+phase+" errno="+error+" existing_clients_unchanged=yes automatic_reconnect=no host_binder=no");System.err.flush();
            throw new IOException("Private Binder transport unavailable before "+phase+": errno="+error);
        }
    }
    private static void loadTransportObserver() throws Exception {
        String dir=System.getenv("KEAL_VM_NATIVE_DIR_REAL");if(dir==null)throw new IOException("Native runtime directory missing");
        File library=new File(new File(dir).getCanonicalFile(),"libguestboot.so");
        if(!library.isFile()||Files.isSymbolicLink(library.toPath()))throw new IOException("Private transport shim missing");
        // Attach our existing preload DSO to this bootstrap classloader for
        // JNI lookup. No original framework/native implementation is replaced.
        System.load(library.getCanonicalPath());
        requirePrivateBinderTransport("bootstrap_observer_attach");
        System.err.println("KealVM_PRIVATE_TRANSPORT_OBSERVER_ATTACHED actual_control_and_current_thread_FD_checked=yes original_guest_ELFs_unchanged=yes");System.err.flush();
    }

    private static File child(File root,String relative) throws IOException {
        if(relative.startsWith("/")||relative.indexOf('\\')>=0)throw new IOException("Unsafe APEX path");
        File at=root;for(String part:relative.split("/",-1)){
            if(part.isEmpty()||part.equals(".")||part.equals(".."))throw new IOException("Unsafe APEX path");at=new File(at,part);
            if(Files.isSymbolicLink(at.toPath()))throw new IOException("Symlink APEX path");
        }
        if(!at.getCanonicalPath().startsWith(root.getCanonicalPath()+File.separator))throw new IOException("APEX root escape");return at;
    }
    private static String hash(File file) throws Exception {
        MessageDigest md=MessageDigest.getInstance("SHA-256");try(InputStream in=new FileInputStream(file)){byte[] b=new byte[65536];int n;while((n=in.read(b))!=-1)md.update(b,0,n);}
        StringBuilder out=new StringBuilder(64);for(byte x:md.digest())out.append(String.format(java.util.Locale.ROOT,"%02x",x&255));return out.toString();
    }
    private static final class Module {
        final String name,packageName;final boolean active;final Parcelable info;
        Module(String name,String packageName,boolean active,Parcelable info){this.name=name;this.packageName=packageName;this.active=active;this.info=info;}
    }
    private static final class ApexCatalog extends Binder {
        static final String DESCRIPTOR="android.apex.IApexService";
        final List<Module> modules=new ArrayList<>();final Map<Integer,String> transactions=new HashMap<>();final Class<?> infoClass;
        ApexCatalog(File root) throws Exception {
            File receipt=child(root,".keal_vm-apex-ready");
            if(!receipt.isFile()||receipt.length()>256)throw new IOException("APEX receipt not materialized");
            String[] ids=new String(Files.readAllBytes(receipt.toPath()),StandardCharsets.US_ASCII).trim().split("\n",-1);
            if(ids.length!=2||!ids[0].matches("[0-9a-f]{64}")||!ids[1].matches("[0-9a-f]{64}"))throw new IOException("APEX content-addressed receipt malformed");
            String expected=ids[0];File source=child(root,"system/etc/keal_vm-apex/catalog-"+expected+".json");
            if(!source.isFile()||source.length()>4194304L||!hash(source).equals(expected))throw new IOException("APEX catalog/receipt mismatch");
            File ownJar=child(root,"system/framework/keal_vm-bootstrap-"+ids[1]+".jar");
            if(!ownJar.isFile()||!hash(ownJar).equals(ids[1]))throw new IOException("Bootstrap content identity mismatch");
            JSONObject catalog=new JSONObject(new String(Files.readAllBytes(source.toPath()),StandardCharsets.UTF_8));
            if(!ids[1].equals(catalog.getString("bootstrapSha256"))||!catalog.getString("bootstrapPath").equals("system/framework/keal_vm-bootstrap-"+ids[1]+".jar"))throw new IOException("Bootstrap catalog identity mismatch");
            if(catalog.getInt("schema")!=1||!"20261203-apex-v1".equals(catalog.getString("version")))throw new IOException("Unsupported APEX catalog");
            // A nonempty update/session tree is NOT represented as an empty
            // staged state. This implementation only supports factory materialization.
            for(String path:new String[]{"data/apex/active","data/apex/sessions"}){
                File directory=child(root,path);if(directory.exists()){
                    if(!directory.isDirectory())throw new IOException("Invalid APEX update path");String[] entries=directory.list();
                    if(entries==null||entries.length!=0)throw new UnsupportedOperationException("Staged/user APEX state is not implemented");
                }
            }
            Class<?> stub=Class.forName("android.apex.IApexService$Stub");
            for(Field field:stub.getDeclaredFields())if(field.getName().startsWith("TRANSACTION_")){field.setAccessible(true);transactions.put(field.getInt(null),field.getName().substring(12));}
            for(String method:new String[]{"getActivePackages","getAllPackages","getActivePackage"})if(!transactions.containsValue(method))throw new IOException("Unsupported original IApexService ABI: "+method);
            infoClass=Class.forName("android.apex.ApexInfo");if(!Parcelable.class.isAssignableFrom(infoClass))throw new IOException("Original ApexInfo is not Parcelable");
            JSONArray entries=catalog.getJSONArray("modules");if(entries.length()==0||entries.length()>128)throw new IOException("Invalid actual factory package count");Set<String> names=new HashSet<>(),packages=new HashSet<>();
            for(int i=0;i<entries.length();i++){
                JSONObject entry=entries.getJSONObject(i);String name=entry.getString("name");if(!name.matches("[A-Za-z0-9_.-]{1,191}")||!names.add(name))throw new IOException("Invalid/duplicate APEX module");
                File container=child(root,entry.getString("containerPath"));
                if(!container.isFile()||container.length()!=entry.getLong("containerBytes")||!hash(container).equals(entry.getString("containerSha256")))throw new IOException("APEX container identity file missing: "+name);
                boolean active=entry.getBoolean("isActive");String treePath=null;
                if(active){
                    if(entry.isNull("manifestPath")||entry.isNull("treePath"))throw new IOException("Active APEX manifest/tree missing: "+name);
                    File manifest=child(root,entry.getString("manifestPath"));treePath=entry.getString("treePath");
                    if(!manifest.isFile()||!hash(manifest).equals(entry.getString("manifestSha256"))||!child(root,treePath).isDirectory())throw new IOException("APEX tree unavailable: "+name);
                }else if(!entry.isNull("manifestPath")||!entry.isNull("treePath"))throw new IOException("Inactive APEX unexpectedly has active tree: "+name);
                Object info=infoClass.getDeclaredConstructor().newInstance();
                set(info,"moduleName",name);set(info,"modulePath",container.getAbsolutePath());set(info,"preinstalledModulePath",container.getAbsolutePath());
                set(info,"versionCode",entry.getLong("versionCode"));set(info,"versionName",entry.getString("versionName"));set(info,"isFactory",true);set(info,"isActive",active);
                set(info,"hasClassPathJars",entry.getBoolean("hasClassPathJars"));
                // Resolve the ORIGINAL pinned-platform partition constant rather
                // than assuming enum ordinals from an SDK number.
                String partition=entry.getString("partition").toUpperCase(java.util.Locale.ROOT);
                int originalPartition=Class.forName("android.apex.ApexInfo$Partition").getField(partition).getInt(null);
                if(originalPartition<0||originalPartition>127)throw new IOException("Unsupported original partition ABI");
                set(info,"partition",Byte.valueOf((byte)originalPartition));
                // No staged/update action is performed by this read-only service.
                // Other original Parcelable fields keep their platform defaults.
                String packageName=entry.getString("packageName");if(!packageName.matches("[A-Za-z0-9_.]{1,191}")||!packages.add(packageName))throw new IOException("Invalid/duplicate APEX package identity");
                modules.add(new Module(name,packageName,active,(Parcelable)info));
            }
            attachInterface(null,DESCRIPTOR);
        }
        private void set(Object value,String name,Object data) throws Exception {infoClass.getField(name).set(value,data);}
        private Parcelable[] array(boolean activeOnly){int count=0;for(Module module:modules)if(!activeOnly||module.active)count++;Parcelable[] out=(Parcelable[])Array.newInstance(infoClass,count);int i=0;for(Module module:modules)if(!activeOnly||module.active)out[i++]=module.info;return out;}
        @Override protected boolean onTransact(int code,Parcel data,Parcel reply,int flags) throws RemoteException {
            if(code==IBinder.INTERFACE_TRANSACTION){if(reply!=null)reply.writeString(DESCRIPTOR);return true;}
            String method=transactions.get(code);if(method==null)return super.onTransact(code,data,reply,flags);
            data.enforceInterface(DESCRIPTOR);
            if(reply==null){System.err.println("KealVM_APEX_REJECTED_ONEWAY method="+method);return false;}
            try {
                if(method.equals("getActivePackages")||method.equals("getAllPackages")){
                    data.enforceNoDataAvail();boolean activeOnly=method.equals("getActivePackages");Parcelable[] values=array(activeOnly);reply.writeNoException();reply.writeTypedArray(values,Parcelable.PARCELABLE_WRITE_RETURN_VALUE);
                    System.err.println("KealVM_APEX_QUERY method="+method+" count="+values.length);System.err.flush();return true;
                }
                if(method.equals("getActivePackage")){
                    String query=data.readString();data.enforceNoDataAvail();Parcelable found=null;for(Module module:modules)if(module.active&&(module.name.equals(query)||module.packageName.equals(query))){found=module.info;break;}
                    reply.writeNoException();reply.writeTypedObject(found,Parcelable.PARCELABLE_WRITE_RETURN_VALUE);
                    System.err.println("KealVM_APEX_QUERY method=getActivePackage found="+(found!=null));System.err.flush();return true;
                }
                // Do not fabricate install/update/mount/session/reboot success,
                // a package inventory for staged state, or empty pending sessions.
                reply.writeException(new UnsupportedOperationException("KealVM factory APEX catalog only; operation not implemented: "+method));return true;
            }catch(RuntimeException error){reply.setDataSize(0);reply.setDataPosition(0);reply.writeException(error);return true;}
        }
    }
    /** Bootstrap-only authority for this private runtime's actual App UID.
     * This is an explicit private runtime capability, not a package permission
     * inventory, privileged Android UID, or a general allow-all controller.
     * PermissionCache in original libbinder is UID-keyed: this intentionally
     * grants ONLY private-compositor access across the shared real App UID.
     * It does NOT claim per-package isolation for co-UID guest processes.
     * Original PackageManager may replace the registration in this same owner;
     * already-cached native proxies are forwarded to that live replacement.
     */
    private static final class BootstrapPermission extends Binder {
        private static final String DESCRIPTOR="android.os.IPermissionController";
        private final int ownerPid=android.os.Process.myPid(),ownerUid=android.os.Process.myUid();
        private final Method lookup;
        private final Map<Integer,String> transactions=new HashMap<>();
        BootstrapPermission() throws Exception {
            Class<?> stub=Class.forName("android.os.IPermissionController$Stub");
            for(Field f:stub.getDeclaredFields())if(f.getName().startsWith("TRANSACTION_")){f.setAccessible(true);transactions.put(f.getInt(null),f.getName().substring(12));}
            if(!transactions.containsValue("checkPermission"))throw new IOException("Unsupported original IPermissionController ABI");
            Class.forName("android.os.IPermissionController").getDeclaredMethod("checkPermission",String.class,int.class,int.class);
            lookup=Class.forName("android.os.ServiceManager").getDeclaredMethod("checkService",String.class);
            attachInterface(null,DESCRIPTOR);
        }
        @Override protected boolean onTransact(int code,Parcel data,Parcel reply,int flags) throws RemoteException {
            if(code==IBinder.INTERFACE_TRANSACTION){if(reply!=null)reply.writeString(DESCRIPTOR);return true;}
            try {
                IBinder replacement=(IBinder)lookup.invoke(null,"permission");
                if(replacement!=null&&replacement!=this){
                    data.setDataPosition(0);
                    return replacement.transact(code,data,reply,flags);
                }
            }catch(ReflectiveOperationException error){throw new IllegalStateException("Cannot inspect live permission owner",error);}
            String method=transactions.get(code);if(method==null)return super.onTransact(code,data,reply,flags);
            data.enforceInterface(DESCRIPTOR);
            if(reply==null||(flags&IBinder.FLAG_ONEWAY)!=0)return false;
            if(!method.equals("checkPermission")){
                reply.writeException(new UnsupportedOperationException("Bootstrap display capability only; no package/runtime permission/AppOps database: "+method));return true;
            }
            String permission=data.readString();int pid=data.readInt(),uid=data.readInt();data.enforceNoDataAvail();
            boolean allowed=pid>0&&uid==ownerUid&&Binder.getCallingUid()==ownerUid&&"android.permission.ACCESS_SURFACE_FLINGER".equals(permission);
            reply.writeNoException();reply.writeInt(allowed?1:0);
            System.err.println("KealVM_BOOTSTRAP_PERMISSION decision="+(allowed?"allow":"deny")+" permission="+permission+" target_pid="+pid+" target_uid="+uid+" caller_pid="+Binder.getCallingPid()+" owner_pid="+ownerPid+" policy=app-private-display-uid-v1 host_privilege=no");System.err.flush();return true;
        }
    }
    /** Publish the ALREADY STARTED ORIGINAL AMS before PackageManager asks it
     * for the real server process's own permissions. In a normal boot UID 1000
     * avoids this cycle; an actual unprivileged App UID must use original AMS.
     * No stand-in IActivityManager, synthetic UID, method return override, or
     * systemReady flag. The original setSystemProcess can publish it again.
     */
    private static void publishOriginalActivityWhenStarted() {
        final Thread bootstrapThread=Thread.currentThread();
        Thread publisher=new Thread(() -> {
            try {
                Class<?> local=Class.forName("com.android.server.LocalServices");
                Class<?> key=Class.forName("android.app.ActivityManagerInternal");
                Method get=local.getDeclaredMethod("getService",Class.class);
                Class<?> manager=Class.forName("android.os.ServiceManager");
                Method lookup=manager.getDeclaredMethod("checkService",String.class);
                Method add=manager.getDeclaredMethod("addService",String.class,IBinder.class);
                long deadline=System.nanoTime()+45000000000L;
                while(System.nanoTime()<deadline){
                    Object internal=get.invoke(null,key);
                    if(internal==null){Thread.sleep(20);continue;}
                    if(!internal.getClass().getName().equals("com.android.server.am.ActivityManagerService$LocalService"))throw new IOException("Unknown original ActivityManagerInternal implementation");
                    Field field=internal.getClass().getDeclaredField("this$0");field.setAccessible(true);Object actual=field.get(internal);
                    if(actual==null||!actual.getClass().getName().equals("com.android.server.am.ActivityManagerService")||!(actual instanceof IBinder))throw new IOException("Original live AMS owner unavailable");
                    Class<?> ams=actual.getClass();Field realPid=ams.getDeclaredField("MY_PID");realPid.setAccessible(true);
                    if(realPid.getInt(null)!=android.os.Process.myPid())throw new IOException("Original AMS process identity mismatch");
                    IBinder prior=(IBinder)lookup.invoke(null,"activity");
                    if(prior!=null&&prior!=actual)throw new IOException("Refuse to replace a different live ActivityManager");
                    if(prior==null)add.invoke(null,"activity",(IBinder)actual);
                    installAlarmDateChangeClient(actual,bootstrapThread);
                    Field ready=ams.getDeclaredField("mSystemReady");ready.setAccessible(true);
                    System.err.println("KealVM_ORIGINAL_AMS_PUBLISHED actual_class="+actual.getClass().getName()+" observed_original_LocalServices=yes constructed_by_original_SystemServer=yes actual_pid="+android.os.Process.myPid()+" actual_uid="+android.os.Process.myUid()+" original_systemReady="+ready.getBoolean(actual)+" ready_flag_written=no permission_overrides=no");System.err.flush();return;
                }
                System.err.println("KealVM_ORIGINAL_AMS_NOT_PUBLISHED reason=original_local_service_not_observed deadline_ms=45000 no_placeholder=yes");
            }catch(Throwable error){System.err.println("KealVM_ORIGINAL_AMS_PUBLICATION_FAILED no_placeholder=yes");error.printStackTrace(System.err);System.err.flush();}
        },"keal_vm-original-ams-publisher");
        publisher.setDaemon(true);publisher.start();
    }
    // Bootstrap local compatibility adapter: evaluate this running core process's compatibility
    // against its actual parsed APK using ORIGINAL config/calculator/enforcer.
    // No package inventory, package service, UID 1000, or default bool override.
    private static android.content.pm.ApplicationInfo parseActualCoreManifest(File root) throws Exception {
        final int ownerUid=android.os.Process.myUid();File apk=child(root,"system/framework/framework-res.apk");
        if(!apk.isFile()||Files.isSymbolicLink(apk.toPath()))throw new IOException("Missing original core APK");
        android.system.StructStat stat=android.system.Os.stat(apk.getAbsolutePath());
        if(stat.st_uid!=ownerUid)throw new IOException("Core file/process actual UID mismatch");
            Class<?> input=Class.forName("android.content.pm.parsing.result.ParseInput"),callbackType=Class.forName("com.android.internal.pm.pkg.parsing.ParsingPackageUtils$Callback");
            Object parseInput=Class.forName("android.content.pm.parsing.result.ParseTypeImpl").getDeclaredMethod("forParsingWithoutPlatformCompat").invoke(null);
            Object callback=Proxy.newProxyInstance(callbackType.getClassLoader(),new Class<?>[]{callbackType},(proxy,method,args)->{
                String operation=method.getName();
                if(operation.equals("toString"))return "KealVMOriginalCoreParserCallbacks";
                if(operation.equals("hashCode"))return System.identityHashCode(proxy);
                if(operation.equals("equals"))return proxy==args[0];
                if(operation.equals("startParsingPackage")){
                    Class<?> impl=Class.forName("com.android.internal.pm.parsing.pkg.PackageImpl");
                    return impl.getDeclaredMethod("forParsing",String.class,String.class,String.class,android.content.res.TypedArray.class,boolean.class,callbackType).invoke(null,args[0],args[1],args[2],args[3],args[4],proxy);
                }
                Class<?> config=Class.forName("com.android.server.SystemConfig");Object actual=config.getDeclaredMethod("getInstance").invoke(null);
                if(operation.equals("getHiddenApiWhitelistedApps")||operation.equals("getInstallConstraintsAllowlist"))return config.getDeclaredMethod(operation).invoke(actual);
                if(operation.equals("hasFeature")){Object features=config.getDeclaredMethod("getAvailableFeatures").invoke(actual);return ((Map<?,?>)features).containsKey(args[0]);}
                throw new UnsupportedOperationException("Unknown original parser callback: "+operation);
            });
            Class<?> utils=Class.forName("com.android.internal.pm.pkg.parsing.ParsingPackageUtils");
            int parseFlags=utils.getDeclaredField("PARSE_IS_SYSTEM_DIR").getInt(null);
            Class<?> configClass=Class.forName("com.android.server.SystemConfig");Object config=configClass.getDeclaredMethod("getInstance").invoke(null);
            List<?> actualSplits=(List<?>)configClass.getDeclaredMethod("getSplitPermissions").invoke(config);List<Object> splitPermissions=new ArrayList<>();
            Class<?> splitParcelable=Class.forName("android.content.pm.permission.SplitPermissionInfoParcelable");
            Constructor<?> splitConstructor=Class.forName("android.permission.PermissionManager$SplitPermissionInfo").getDeclaredConstructor(splitParcelable);splitConstructor.setAccessible(true);
            for(Object entry:actualSplits){if(Class.forName("android.permission.PermissionManager$SplitPermissionInfo").isInstance(entry))splitPermissions.add(entry);else if(splitParcelable.isInstance(entry))splitPermissions.add(splitConstructor.newInstance(entry));else throw new IOException("Unsupported original split permission ABI: "+entry.getClass().getName());}
            Object result=utils.getDeclaredMethod("parseDefault",input,File.class,int.class,List.class,boolean.class,callbackType).invoke(null,parseInput,apk,parseFlags,splitPermissions,false,callback);
            Class<?> parseResult=Class.forName("android.content.pm.parsing.result.ParseResult");
            if((Boolean)parseResult.getDeclaredMethod("isError").invoke(result))throw new IOException("Original core parse failed: "+parseResult.getDeclaredMethod("getErrorMessage").invoke(result),(Throwable)parseResult.getDeclaredMethod("getException").invoke(result));
            Object parsed=parseResult.getDeclaredMethod("getResult").invoke(result);
            Object app=parsed.getClass().getDeclaredMethod("toAppInfoWithoutState").invoke(parsed);
            if(!(app instanceof android.content.pm.ApplicationInfo))throw new IOException("Original modern core parser returned no ApplicationInfo");
            android.content.pm.ApplicationInfo core=new android.content.pm.ApplicationInfo((android.content.pm.ApplicationInfo)app);
            if(!"android".equals(core.packageName))throw new IOException("Materialized core manifest is not android");
            // This is a new private-runtime metadata association to the actual
            // execution owner, not a kernel UID override or fabricated 1000.
            core.uid=stat.st_uid;
            System.err.println("KealVM_CORE_MANIFEST_PARSED sha256="+hash(apk)+" original_modern_parser=yes package="+core.packageName+" target_sdk="+core.targetSdkVersion+" actual_file_process_uid="+ownerUid+" real_split_permissions="+splitPermissions.size()+" kernel_identity_overrides=no package_registry_placeholder=no");System.err.flush();
            return core;
    }
    /** Adapt ONLY the process-local cache client; never replace the registered
     * original PlatformCompat Binder. Its concrete type and identity stay intact.
     * Bootstrap self-process queries use a parsed original core APK and ORIGINAL
     * enforcement/calculation, not an invented package inventory or constant bool.
     */
    private static void installLocalCoreCompatCache(File root) throws Exception {
        final android.content.pm.ApplicationInfo core=parseActualCoreManifest(root);
        Class<?> changes=Class.forName("android.app.compat.CompatChanges");
        Field cacheField=changes.getDeclaredField("QUERY_CACHE");cacheField.setAccessible(true);Object cache=cacheField.get(null);
        Field targetField=cache.getClass().getDeclaredField("mPlatformCompat");targetField.setAccessible(true);
        if(targetField.get(cache)!=null)throw new IOException("Unexpected preexisting compat cache owner");
        Class<?> iface=Class.forName("com.android.internal.compat.IPlatformCompat");
        Method lookup=Class.forName("android.os.ServiceManager").getDeclaredMethod("checkService",String.class);
        Class<?> stub=Class.forName("com.android.internal.compat.IPlatformCompat$Stub");
        Method enforce=stub.getDeclaredMethod("isChangeEnabledByUid_enforcePermission");enforce.setAccessible(true);
        Class<?> platform=Class.forName("com.android.server.compat.PlatformCompat");
        Method evaluate=platform.getDeclaredMethod("isChangeEnabledInternal",long.class,android.content.pm.ApplicationInfo.class);evaluate.setAccessible(true);
        Object localClient=Proxy.newProxyInstance(iface.getClassLoader(),new Class<?>[]{iface},(proxy,method,args)->{
            if(method.getName().equals("toString"))return "KealVMLocalCoreCompatClient";
            if(method.getName().equals("hashCode"))return System.identityHashCode(proxy);
            if(method.getName().equals("equals"))return proxy==args[0];
            try {
                IBinder original=(IBinder)lookup.invoke(null,"platform_compat");
                if(original==null||!platform.isInstance(original)||!original.getClass().getName().equals("com.android.server.compat.PlatformCompat"))throw new IllegalStateException("Original concrete PlatformCompat service is unavailable");
                boolean packagePublished=lookup.invoke(null,"package")!=null;
                if(packagePublished){
                    // Real PMS owns inventory now; discard this local adapter.
                    synchronized(cache){if(targetField.get(cache)==proxy){cache.getClass().getMethod("clear").invoke(cache);targetField.set(cache,original);}}
                    System.err.println("KealVM_CORE_COMPAT_HANDOFF actual_PMS_registered=yes original_concrete_service_restored=yes");System.err.flush();
                }
                if(!packagePublished&&method.getName().equals("isChangeEnabledByUid")&&args.length==2&&((Integer)args[1])==core.uid&&Binder.getCallingPid()==android.os.Process.myPid()&&Binder.getCallingUid()==core.uid){
                    enforce.invoke(original); // Original PermissionEnforcer, not an allow override.
                    boolean enabled=(Boolean)evaluate.invoke(original,((Long)args[0]).longValue(),new android.content.pm.ApplicationInfo(core));
                    System.err.println("KealVM_CORE_COMPAT_EVALUATED change="+args[0]+" enabled="+enabled+" actual_uid="+core.uid+" actual_caller_pid="+Binder.getCallingPid()+" original_service_identity_unchanged=yes original_enforcer=yes original_calculator=yes source=parsed_original_core_apk package_inventory_fabricated=no");System.err.flush();return enabled;
                }
                return method.invoke(original,args);
            }catch(InvocationTargetException ex){throw ex.getCause();}
        });
        synchronized(cache){targetField.set(cache,localClient);}
        System.err.println("KealVM_CORE_COMPAT_LOCAL_CLIENT_INSTALLED service_registration_untouched=yes nonself_queries=original fallback_after_real_PMS=yes permission_override=no");System.err.flush();
    }

    /** Bootstrap prewarm of ORIGINAL PM's derived user-badge cache from the
     * same process's ORIGINAL UserManagerInternal metadata. No user creation,
     * permission grant, synthetic user flags or public UMS check overrides.
     * Existing invalidation stays owned by original PMS/UserNeedsBadgingCache.
     */
    private static void prewarmOriginalUserBadging() {
        Thread worker=new Thread(()->{
            try {
                Class<?> services=Class.forName("com.android.server.LocalServices");Method get=services.getDeclaredMethod("getService",Class.class);
                Class<?> pmKey=Class.forName("android.content.pm.PackageManagerInternal"),userKey=Class.forName("com.android.server.pm.UserManagerInternal");
                long deadline=System.nanoTime()+300000000000L;
                while(System.nanoTime()<deadline){
                    Object pmLocal=get.invoke(null,pmKey),userLocal=get.invoke(null,userKey);
                    if(pmLocal==null||userLocal==null){Thread.sleep(10);continue;}
                    if(!pmLocal.getClass().getName().equals("com.android.server.pm.PackageManagerService$PackageManagerInternalImpl")||!userLocal.getClass().getName().equals("com.android.server.pm.UserManagerService$LocalService"))throw new IOException("Unexpected original PM/user local services");
                    Field owner=pmLocal.getClass().getDeclaredField("this$0");owner.setAccessible(true);Object pm=owner.get(pmLocal);
                    Field badgeField=pm.getClass().getDeclaredField("mUserNeedsBadging");badgeField.setAccessible(true);Object badge=badgeField.get(pm);
                    if(badge==null){Thread.sleep(10);continue;}
                    Field lockField=badge.getClass().getDeclaredField("mLock"),cacheField=badge.getClass().getDeclaredField("mUserCache");lockField.setAccessible(true);cacheField.setAccessible(true);
                    Object lock=lockField.get(badge);android.util.SparseBooleanArray cache=(android.util.SparseBooleanArray)cacheField.get(badge);
                    Method ids=userLocal.getClass().getDeclaredMethod("getUserIds"),info=userLocal.getClass().getDeclaredMethod("getUserInfo",int.class);ids.setAccessible(true);info.setAccessible(true);
                    int[] actualIds=(int[])ids.invoke(userLocal);if(actualIds.length==0){Thread.sleep(10);continue;}if(actualIds.length>128)throw new IOException("Original user metadata exceeds bounds");
                    for(int id:actualIds){
                        Object actualInfo=info.invoke(userLocal,id);if(actualInfo==null)throw new IOException("Original user vanished during badge snapshot");
                        int actualId=actualInfo.getClass().getField("id").getInt(actualInfo);if(actualId!=id)throw new IOException("Original user ID mismatch");
                        boolean managed=(Boolean)actualInfo.getClass().getDeclaredMethod("isManagedProfile").invoke(actualInfo);
                        synchronized(lock){if(cache.indexOfKey(id)<0)cache.put(id,managed);}
                        System.err.println("KealVM_ORIGINAL_USER_BADGE_CACHED user="+id+" managed="+managed+" source=original_UserManagerInternal no_user_created=yes no_permission_grant=yes no_public_user_service_replaced=yes");System.err.flush();
                    }
                    return;
                }
                System.err.println("KealVM_ORIGINAL_USER_BADGE_UNAVAILABLE no_default_inserted=yes");
            }catch(Throwable error){System.err.println("KealVM_ORIGINAL_USER_BADGE_FAILED no_default_inserted=yes");error.printStackTrace(System.err);System.err.flush();}
        },"keal_vm-original-user-badge-prewarm");worker.setDaemon(true);worker.start();
    }

    /** Early diagnostic transport: do not recursively report a WTF
     * about missing DropBox through missing DropBox. Every original throwable
     * remains in raw stderr; uncaught exceptions/Watchdog are NOT intercepted.
     * Restore the platform's own reporter after a real DropBox is registered.
     */
    private static void installEarlyWtfSink() throws Exception {
        Class<?> log=Class.forName("android.util.Log"),iface=Class.forName("android.util.Log$TerribleFailureHandler");
        Method set=log.getDeclaredMethod("setWtfHandler",iface);Field old=log.getDeclaredField("sWtfHandler");old.setAccessible(true);Object original=old.get(null);
        Method lookup=Class.forName("android.os.ServiceManager").getDeclaredMethod("checkService",String.class);
        Object sink=Proxy.newProxyInstance(iface.getClassLoader(),new Class<?>[]{iface},(proxy,method,args)->{
            if(method.getName().equals("toString"))return "KealVMEarlyRawWtfReporter";
            if(method.getName().equals("hashCode"))return System.identityHashCode(proxy);
            if(method.getName().equals("equals"))return proxy==args[0];
            if(!method.getName().equals("onTerribleFailure"))throw new UnsupportedOperationException(method.getName());
            String message=((Throwable)args[1]).getMessage();
            boolean earlyInfrastructure=("SystemConfig".equals(args[0])&&message!=null&&message.contains("process other than system_server"))||("SystemServiceRegistry".equals(args[0])&&message!=null&&message.contains("dropbox"));
            if(!earlyInfrastructure){try{return method.invoke(original,args);}catch(InvocationTargetException error){throw error.getCause();}}
            IBinder dropbox=(IBinder)lookup.invoke(null,"dropbox");
            if(dropbox!=null){
                set.invoke(null,original);System.err.println("KealVM_WTF_REPORTER_HANDOFF real_dropbox_registered=yes original_handler_restored=yes");
                try{return method.invoke(original,args);}catch(InvocationTargetException error){throw error.getCause();}
            }
            System.err.println("KealVM_EARLY_WTF_RAW_REPORT tag="+args[0]+" system_flag="+args[2]+" real_dropbox=unavailable original_throwable_preserved=yes no_service_ready_claim=yes");
            ((Throwable)args[1]).printStackTrace(System.err);System.err.flush();return null;
        });
        set.invoke(null,sink);System.err.println("KealVM_EARLY_WTF_REPORTER target=raw_stderr no_DropBox_placeholder=yes uncaught_exception_handler_unchanged=yes Watchdog_unchanged=yes");System.err.flush();
    }

    /** Process-local bootstrap role discovery. Only this original live Computer's
     * AppsFilterSnapshot client is adapted; the original global AppsFilter,
     * package/UID inventory, permission state and public queries are untouched.
     * A real pre-service constructor query may see a candidate only when the
     * ORIGINAL raw resolver returns it for that role. No ResolveInfo is created.
     */
    static final class InternalRoleQueryGate {
        static String role(boolean bootstrapThread,boolean actualSelfCaller,boolean unpublished,boolean sameLiveComputer,boolean actualUid,boolean callerSettingAbsent,int user,StackTraceElement[] frames){
            if(!bootstrapThread||!actualSelfCaller||!sameLiveComputer||!actualUid||!callerSettingAbsent||user!=0||frames==null)return null;
            boolean wifiAction=false,wifiOverlay=false,wifiResourcesContext=false,wifiGetResources=false,wifiInjector=false,wifiService=false,wifiJarStart=false,wifiSystemServer=false;
            for(StackTraceElement frame:frames){
                String c=frame.getClassName(),m=frame.getMethodName();
                if(c.equals("android.net.wifi.WifiContext")&&m.equals("getApkPkgNameForAction"))wifiAction=true;
                if(c.equals("android.net.wifi.WifiContext")&&m.equals("getWifiOverlayApkPkgName"))wifiOverlay=true;
                if(c.equals("android.net.wifi.WifiContext")&&m.equals("getResourcesApkContext"))wifiResourcesContext=true;
                if(c.equals("android.net.wifi.WifiContext")&&m.equals("getResources"))wifiGetResources=true;
                if(c.equals("com.android.server.wifi.WifiInjector")&&m.equals("<init>"))wifiInjector=true;
                if(c.equals("com.android.server.wifi.WifiService")&&m.equals("<init>"))wifiService=true;
                if(c.equals("com.android.server.SystemServiceManager")&&m.equals("startServiceFromJar"))wifiJarStart=true;
                if(c.equals("com.android.server.SystemServer")&&m.equals("startOtherServices"))wifiSystemServer=true;
            }
            if(wifiAction&&!wifiQueryDiagnosticPrinted){wifiQueryDiagnosticPrinted=true;System.err.println("KealVM_WIFI_QUERY_GATE_DIAGNOSTIC unpublished="+unpublished+" overlay="+wifiOverlay+" resources_context="+wifiResourcesContext+" get_resources="+wifiGetResources+" injector="+wifiInjector+" service="+wifiService+" jar_start="+wifiJarStart+" system_server="+wifiSystemServer);System.err.flush();}
            if(!unpublished&&wifiAction&&wifiOverlay&&wifiResourcesContext&&wifiGetResources&&wifiInjector&&wifiService&&wifiJarStart&&wifiSystemServer)return "wifi-resources";
            if(!bootstrapThread||!unpublished)return null;
            String role=null;boolean constructor=false,activityQuery=false,serviceQuery=false,packageQuery=false,ensureSystem=false;
            for(StackTraceElement frame:frames){
                if(frame.getClassName().equals("com.android.server.pm.PackageManagerService")){
                    String method=frame.getMethodName();
                    if(method.equals("getRequiredInstallerLPr"))role="installer";
                    else if(method.equals("getRequiredUninstallerLPr"))role="uninstaller";
                    else if(method.equals("getRequiredPermissionControllerLPr"))role="permission-controller";
                    else if(method.equals("getStorageManagerPackageName"))role="storage-manager";
                    else if(method.equals("getSetupWizardPackageNameImpl"))role="setup-wizard";
                    else if(method.equals("getRequiredServicesExtensionPackageLPr"))role="services-extension";
                    else if(method.equals("getRequiredSdkSandboxPackageName"))role="sdk-sandbox";
                    else if(method.equals("ensureSystemPackageName"))ensureSystem=true;
                    else if(method.equals("<init>"))constructor=true;
                }
                if(frame.getClassName().equals("com.android.server.pm.ComputerEngine")){
                    String method=frame.getMethodName();
                    if(method.equals("queryIntentActivitiesInternal"))activityQuery=true;
                    if(method.equals("queryIntentServicesInternal"))serviceQuery=true;
                    if(method.equals("getPackageInfo")||method.equals("getPackageInfoInternal")||method.equals("generatePackageInfo"))packageQuery=true;
                }
            }
            if(!constructor)return null;
            if(role==null&&packageQuery)return "permission-controller-metadata";
            if(role==null)return null;
            if(role.equals("services-extension"))return ensureSystem&&packageQuery?role:null;
            if(role.equals("sdk-sandbox"))return serviceQuery?role:null;
            return activityQuery?role:null;
        }
    }
    /** Exact system-server createPackageContext read for the one pinned WiFi
     * resources APK. Package must be the original PMS object, installed for
     * user 0 and sourced from the real guest WiFi APEX. Every other app-filter
     * query continues through the original AppsFilterSnapshot. */
    static final class WifiResourcesPackageContextGate {
        static boolean permits(boolean main,boolean self,boolean sameComputer,boolean callerSettingAbsent,int callerUid,int user,String targetPackage,StackTraceElement[] frames){
            if(!main||!self||!sameComputer||!callerSettingAbsent||callerUid<=0||user!=0||!"com.android.wifi.resources".equals(targetPackage)||frames==null)return false;
            boolean contextCreate=false,resourceContext=false,wifiResources=false,wifiInjector=false,wifiService=false,jarStart=false,systemServer=false,applicationInfo=false;
            for(StackTraceElement frame:frames){String c=frame.getClassName(),m=frame.getMethodName();
                if(c.equals("android.app.ContextImpl")&&m.equals("createPackageContextAsUser"))contextCreate=true;
                if(c.equals("android.net.wifi.WifiContext")&&m.equals("getResourcesApkContext"))resourceContext=true;
                if(c.equals("android.net.wifi.WifiContext")&&m.equals("getResources"))wifiResources=true;
                if(c.equals("com.android.server.wifi.WifiInjector")&&m.equals("<init>"))wifiInjector=true;
                if(c.equals("com.android.server.wifi.WifiService")&&m.equals("<init>"))wifiService=true;
                if(c.equals("com.android.server.SystemServiceManager")&&m.equals("startServiceFromJar"))jarStart=true;
                if(c.equals("com.android.server.SystemServer")&&m.equals("startOtherServices"))systemServer=true;
                if(c.equals("android.app.ApplicationPackageManager")&&(m.equals("getApplicationInfo")||m.equals("getApplicationInfoAsUser")))applicationInfo=true;
                if((c.equals("android.app.ApplicationPackageManager")||c.equals("android.app.ContextImpl"))&&(m.startsWith("install")||m.startsWith("delete")||m.startsWith("set")||m.startsWith("grant")||m.startsWith("revoke")))return false;
            }
            return contextCreate&&resourceContext&&wifiResources&&wifiInjector&&wifiService&&jarStart&&systemServer&&applicationInfo;
        }
    }

    private static void installInternalRoleVisibility(File root) {
        final Thread bootstrapThread=Thread.currentThread();final int pid=android.os.Process.myPid(),uid=android.os.Process.myUid();
        Thread installer=new Thread(()->{
            List<Object[]> adapted=new ArrayList<>();Field restoreField=null,restoreGlobalField=null;Object restorePm=null,restoreGlobalProxy=null,restoreGlobalOriginal=null;boolean retainExactWifiFilter=false;
            try {
                Method local=Class.forName("com.android.server.LocalServices").getDeclaredMethod("getService",Class.class);
                Class<?> key=Class.forName("android.content.pm.PackageManagerInternal"),engine=Class.forName("com.android.server.pm.ComputerEngine"),filterType=Class.forName("com.android.server.pm.AppsFilterSnapshot");
                Method lookup=Class.forName("android.os.ServiceManager").getDeclaredMethod("checkService",String.class);
                Field target=engine.getDeclaredField("mAppsFilter");target.setAccessible(true);restoreField=target;
                long deadline=System.nanoTime()+300000000000L;Object last=null;
                while(System.nanoTime()<deadline){
                    boolean packagePublished=lookup.invoke(null,"package")!=null;
                    Object internal=local.invoke(null,key);if(internal==null){Thread.sleep(10);continue;}
                    if(!internal.getClass().getName().equals("com.android.server.pm.PackageManagerService$PackageManagerInternalImpl"))throw new IOException("Unexpected PM local owner");
                    Field owner=internal.getClass().getDeclaredField("this$0");owner.setAccessible(true);Object pm=owner.get(internal);
                    Field liveField=pm.getClass().getDeclaredField("mLiveComputer");liveField.setAccessible(true);Object live=liveField.get(pm);
                    if(live==null){Thread.sleep(10);continue;}
                    Object currentLiveFilter=target.get(live);
                    if(currentLiveFilter!=null&&Proxy.isProxyClass(currentLiveFilter.getClass())&&
                            Proxy.getInvocationHandler(currentLiveFilter) instanceof ConnectivityResourcesScopedFilter){
                        Thread.sleep(10);continue; // original read owns this slot; never wrap or replace it
                    }
                    if(live==last&&currentLiveFilter!=internalRoleFilterClient){
                        boolean foundOwned=false;for(Object[] owned:adapted)if(owned[0]==live&&owned[1]==currentLiveFilter){internalRoleFilterClient=currentLiveFilter;foundOwned=true;break;}
                        if(!foundOwned){System.err.println("KealVM_INTERNAL_ROLE_CLIENT_REPLACED same_live_computer=yes package_published="+packagePublished+" replacement_proxy="+Proxy.isProxyClass(currentLiveFilter.getClass())+" rewrapping_exact_wifi_only=yes");System.err.flush();last=null;}
                    }
                    if(live==last){
                        if(packagePublished&&!wifiStateDiagnosticPrinted){
                            wifiStateDiagnosticPrinted=true;retainExactWifiFilter=true;
                            try {
                                System.err.println("KealVM_WIFI_FILTER_STATE proxy_active="+(currentLiveFilter==internalRoleFilterClient)+" filter_class="+currentLiveFilter.getClass().getName());
                                Field resolverField=engine.getDeclaredField("mComponentResolver");resolverField.setAccessible(true);Object resolver=resolverField.get(live);
                                Object wifiState=Class.forName("com.android.server.pm.Computer").getMethod("getPackageStateInternal",String.class).invoke(live,"com.android.wifi.resources");
                                boolean installed=false;String apk="missing";
                                if(wifiState!=null){Object userState=wifiState.getClass().getMethod("getUserStateOrDefault",int.class).invoke(wifiState,0);installed=Boolean.TRUE.equals(userState.getClass().getMethod("isInstalled").invoke(userState));Object parsed=Class.forName("com.android.server.pm.pkg.PackageStateInternal").getMethod("getPkg").invoke(wifiState);if(parsed!=null)apk=(String)Class.forName("com.android.server.pm.pkg.AndroidPackage").getMethod("getBaseApkPath").invoke(parsed);}
                                Method query=Class.forName("com.android.server.pm.resolution.ComponentResolverApi").getDeclaredMethod("queryActivities",Class.forName("com.android.server.pm.Computer"),android.content.Intent.class,String.class,long.class,int.class);query.setAccessible(true);
                                android.content.Intent wifiIntent=new android.content.Intent("com.android.server.wifi.intent.action.SERVICE_WIFI_RESOURCES_APK");
                                long[] queryFlags={0L,0x10000L,0x100000L,0x110000L,0x1c0000L};
                                System.err.println("KealVM_WIFI_PMS_STATE package_state="+(wifiState!=null)+" installed_user0="+installed+" original_apk="+apk);
                                for(long queryFlag:queryFlags){List<?> raw=(List<?>)query.invoke(resolver,live,wifiIntent,null,queryFlag,0);System.err.println("KealVM_WIFI_PMS_QUERY flags=0x"+Long.toHexString(queryFlag)+" matches="+(raw==null?-1:raw.size()));
                                    if(raw!=null)for(Object item:raw){android.content.pm.ResolveInfo ri=(android.content.pm.ResolveInfo)item;android.content.pm.ActivityInfo ai=ri.activityInfo;if(ai!=null)System.err.println("KealVM_WIFI_PMS_COMPONENT package="+ai.packageName+" name="+ai.name+" exported="+ai.exported+" enabled="+ai.enabled+" appFlags=0x"+(ai.applicationInfo==null?"0":Integer.toHexString(ai.applicationInfo.flags))+" uid="+(ai.applicationInfo==null?-1:ai.applicationInfo.uid)+" source="+(ai.applicationInfo==null?"none":ai.applicationInfo.sourceDir));}
                                }
                                System.err.flush();
                            }catch(Throwable diagnosticError){System.err.println("KealVM_WIFI_PMS_STATE_DIAGNOSTIC_FAILED "+diagnosticError);System.err.flush();}
                        }
                        if(packagePublished&&!adapted.isEmpty())retainExactWifiFilter=true;Thread.sleep(50);continue;
                    }
                    if(!live.getClass().getName().equals("com.android.server.pm.ComputerLocked"))throw new IOException("Unexpected live computer");
                    Object original=target.get(live);if(original==null){Thread.sleep(10);continue;}
                    if(original==internalRoleFilterClient){last=live;if(packagePublished)retainExactWifiFilter=true;Thread.sleep(10);continue;}
                    if(Proxy.isProxyClass(original.getClass()))throw new IOException("Unexpected preexisting live visibility client");
                    final Object actualPm=pm,actualComputer=live,actualFilter=original;
                    Method originalQuery=Class.forName("com.android.server.pm.resolution.ComponentResolverApi").getDeclaredMethod("queryActivities",Class.forName("com.android.server.pm.Computer"),android.content.Intent.class,String.class,long.class,int.class);originalQuery.setAccessible(true);
                    Field resolverField=engine.getDeclaredField("mComponentResolver");resolverField.setAccessible(true);final Object resolver=resolverField.get(live);
                    if(packagePublished&&!wifiStateDiagnosticPrinted){
                        wifiStateDiagnosticPrinted=true;
                        try {
                            Object wifiState=Class.forName("com.android.server.pm.Computer").getMethod("getPackageStateInternal",String.class).invoke(live,"com.android.wifi.resources");
                            boolean installed=false;String apk="missing";
                            if(wifiState!=null){Object userState=wifiState.getClass().getMethod("getUserStateOrDefault",int.class).invoke(wifiState,0);installed=Boolean.TRUE.equals(userState.getClass().getMethod("isInstalled").invoke(userState));Object parsed=Class.forName("com.android.server.pm.pkg.PackageStateInternal").getMethod("getPkg").invoke(wifiState);if(parsed!=null)apk=(String)Class.forName("com.android.server.pm.pkg.AndroidPackage").getMethod("getBaseApkPath").invoke(parsed);}
                            Method rawQuery=Class.forName("com.android.server.pm.resolution.ComponentResolverApi").getDeclaredMethod("queryActivities",Class.forName("com.android.server.pm.Computer"),android.content.Intent.class,String.class,long.class,int.class);rawQuery.setAccessible(true);
                            List<?> raw=(List<?>)rawQuery.invoke(resolver,live,new android.content.Intent("com.android.server.wifi.intent.action.SERVICE_WIFI_RESOURCES_APK"),null,0x100000L,0);
                            System.err.println("KealVM_WIFI_PMS_STATE package_state="+(wifiState!=null)+" installed_user0="+installed+" original_apk="+apk+" raw_original_resolver_matches="+(raw==null?-1:raw.size()));System.err.flush();
                            if(raw!=null)for(Object item:raw){android.content.pm.ResolveInfo ri=(android.content.pm.ResolveInfo)item;android.content.pm.ActivityInfo ai=ri.activityInfo;if(ai!=null)System.err.println("KealVM_WIFI_PMS_COMPONENT package="+ai.packageName+" name="+ai.name+" exported="+ai.exported+" enabled="+ai.enabled+" uid="+(ai.applicationInfo==null?-1:ai.applicationInfo.uid)+" source="+(ai.applicationInfo==null?"none":ai.applicationInfo.sourceDir));}
                        }catch(Throwable diagnosticError){System.err.println("KealVM_WIFI_PMS_STATE_DIAGNOSTIC_FAILED "+diagnosticError);}
                        System.err.flush();
                    }
                    Class<?> state=Class.forName("com.android.server.pm.pkg.PackageStateInternal");Method getPkg=state.getMethod("getPkg");Method packageName=Class.forName("com.android.server.pm.pkg.PackageState").getMethod("getPackageName");Method appId=Class.forName("com.android.server.pm.pkg.PackageState").getMethod("getAppId");
                    Object adapter=Proxy.newProxyInstance(filterType.getClassLoader(),new Class<?>[]{filterType},(proxy,method,args)->{
                        if(method.getName().equals("toString"))return "KealVMConstructorRoleVisibility";
                        if(method.getName().equals("hashCode"))return System.identityHashCode(proxy);
                        if(method.getName().equals("equals"))return proxy==args[0];
                        try {
                            boolean self=Binder.getCallingPid()==pid&&Binder.getCallingUid()==uid;
                            boolean unpublished=lookup.invoke(null,"package")==null;
                            if(method.getName().equals("shouldFilterApplication")&&args.length==5){
                                boolean sameComputer=args[0]==actualComputer;
                                String candidateName=args[3]==null?null:(String)packageName.invoke(args[3]);
                                StackTraceElement[] currentFrames=Thread.currentThread().getStackTrace();
                                if(candidateName!=null&&"com.android.wifi.resources".equals(candidateName)&&(wifiFilterCandidateDiagnosticCount++<12||!unpublished)){StringBuilder trace=new StringBuilder();for(StackTraceElement frame:Thread.currentThread().getStackTrace()){String c=frame.getClassName();if(c.contains("WifiContext")||c.contains("PackageManager")||c.contains("ComputerEngine")||c.equals("com.android.server.SystemServer")||c.equals("com.android.server.SystemServiceManager"))trace.append(c).append('#').append(frame.getMethodName()).append(';');}System.err.println("KealVM_WIFI_FILTER_CANDIDATE bootstrap_thread="+(Thread.currentThread()==bootstrapThread)+" self="+self+" unpublished="+unpublished+" same_computer="+sameComputer+" caller_uid="+args[1]+" caller_setting_null="+(args[2]==null)+" user="+args[4]+" stack="+trace);System.err.flush();}
                                // No Connectivity context visibility exception is enabled: this
                                // read has not yet failed in a real run. Preserve the original
                                // filter result, and capture the actual stack if the template matches.
                                if(ConnectivityResourcesPackageContextTrace.matches(Thread.currentThread()==bootstrapThread,
                                        Binder.getCallingPid()==pid,Binder.getCallingUid()==uid,sameComputer,args[2]==null,
                                        method.getName(),(Integer)args[1],uid,(Integer)args[4],candidateName,currentFrames)){
                                    Object result=method.invoke(actualFilter,args);
                                    StringBuilder trace=new StringBuilder();for(StackTraceElement frame:currentFrames)trace.append(frame.getClassName()).append('#').append(frame.getMethodName()).append(';');
                                    System.err.println("KealVM_CONNECTIVITY_CONTEXT_FILTER_TRACE original_filter_invoked=yes original_result="+result+" visibility_exception=no caller_uid="+args[1]+" stack="+trace);System.err.flush();return result;
                                }
                                if(WifiResourcesPackageContextGate.permits(Thread.currentThread()==bootstrapThread,self,sameComputer,args[2]==null,(Integer)args[1],(Integer)args[4],candidateName,currentFrames)){
                                    Object wifiPkg=getPkg.invoke(args[3]);Field allPackages=actualPm.getClass().getDeclaredField("mPackages");allPackages.setAccessible(true);
                                    if(wifiPkg==null||((Map<?,?>)allPackages.get(actualPm)).get("com.android.wifi.resources")!=wifiPkg)throw new IOException("WiFi createPackageContext candidate is not original PMS package object");
                                    Object appState=args[3],userState=appState.getClass().getMethod("getUserStateOrDefault",int.class).invoke(appState,0);
                                    if(!Boolean.TRUE.equals(userState.getClass().getMethod("isInstalled").invoke(userState)))throw new IOException("WiFi resources package is not installed for user0");
                                    File apk=new File((String)Class.forName("com.android.server.pm.pkg.AndroidPackage").getMethod("getBaseApkPath").invoke(wifiPkg)).getCanonicalFile();
                                    String apex=new File(root,"apex/com.android.wifi/priv-app").getCanonicalPath()+File.separator;
                                    if(!apk.getPath().startsWith(apex)||!apk.isFile()||Files.isSymbolicLink(apk.toPath()))throw new IOException("WiFi createPackageContext APK outside guest WiFi APEX");
                                    System.err.println("KealVM_WIFI_RESOURCES_PACKAGE_CONTEXT original_PMS_package_identity=yes installed_user0=yes source_under_guest_wifi_apex=yes exact_createPackageContext_read=yes permission_grant=no UID_override=no");System.err.flush();return false;
                                }
                                String role=InternalRoleQueryGate.role(Thread.currentThread()==bootstrapThread,self,unpublished,sameComputer,((Integer)args[1])==uid,args[2]==null,(Integer)args[4],currentFrames);
                                if(role!=null){
                                    Object pkg=getPkg.invoke(args[3]);String name=(String)packageName.invoke(args[3]);int id=(Integer)appId.invoke(args[3]);
                                    if(pkg==null)throw new IOException("Role target has no real parsed package");
                                    if(role.equals("wifi-resources")){
                                        if(!name.equals("com.android.wifi.resources"))return method.invoke(actualFilter,args);
                                        Field packages=actualPm.getClass().getDeclaredField("mPackages");packages.setAccessible(true);
                                        if(((Map<?,?>)packages.get(actualPm)).get(name)!=pkg)throw new IOException("WiFi resource package object differs from original PMS owner");
                                        Object androidPackage=Class.forName("com.android.server.pm.pkg.AndroidPackage").getMethod("getBaseApkPath").invoke(pkg);
                                        File source=new File((String)androidPackage).getCanonicalFile();
                                        String expectedRoot=new File(root,"apex/com.android.wifi/priv-app").getCanonicalPath()+File.separator;
                                        if(!source.getPath().startsWith(expectedRoot)||!source.isFile()||Files.isSymbolicLink(source.toPath()))throw new IOException("WiFi resource APK is outside the original guest WiFi APEX");
                                        android.content.Intent wifiIntent=new android.content.Intent("com.android.server.wifi.intent.action.SERVICE_WIFI_RESOURCES_APK");
                                        List<?> rawMatches=(List<?>)originalQuery.invoke(resolver,args[0],wifiIntent,null,0x1c0000L,0);
                                        boolean exactOriginalComponent=false;
                                        if(rawMatches!=null)for(Object item:rawMatches){
                                            android.content.pm.ResolveInfo info=(android.content.pm.ResolveInfo)item;
                                            android.content.pm.ActivityInfo component=info.activityInfo;
                                            if(component!=null&&name.equals(component.packageName)&&"android.app.Activity".equals(component.name)&&component.exported&&component.applicationInfo!=null&&component.applicationInfo.uid==id){
                                                File resolved=new File(component.applicationInfo.sourceDir).getCanonicalFile();
                                                if(!resolved.equals(source))throw new IOException("Original WiFi resolver source differs from PackageState APK");
                                                exactOriginalComponent=true;break;
                                            }
                                        }
                                        if(!exactOriginalComponent){System.err.println("KealVM_WIFI_QUERY_GATE_NO_RAW_MATCH candidate="+name+" raw_matches="+(rawMatches==null?-1:rawMatches.size())+" source="+source.getPath());System.err.flush();return method.invoke(actualFilter,args);}
                                        System.err.println("KealVM_INTERNAL_ROLE_VISIBILITY role=wifi-resources candidate="+name+" actual_uid="+uid+" actual_pid="+pid+" original_live_package_object_identity=yes original_resolver_component=android.app.Activity action=SERVICE_WIFI_RESOURCES_APK source_under_guest_wifi_apex=yes scope=WifiContext_getResources_constructor_query_only public_filter_unchanged=yes package_inventory_unchanged=yes permission_grant=no UID_override=no");System.err.flush();return false;
                                    }
                                    if(role.equals("permission-controller-metadata")){
                                        Field actualRole=actualPm.getClass().getDeclaredField("mRequiredPermissionControllerPackage");actualRole.setAccessible(true);
                                        if(!name.equals(actualRole.get(actualPm)))return method.invoke(actualFilter,args);
                                        Field packages=actualPm.getClass().getDeclaredField("mPackages");packages.setAccessible(true);if(((Map<?,?>)packages.get(actualPm)).get(name)!=pkg)throw new IOException("Original permission-controller package object mismatch");
                                        File source=new File((String)Class.forName("com.android.server.pm.pkg.AndroidPackage").getMethod("getBaseApkPath").invoke(pkg)).getCanonicalFile();
                                        if(!source.getPath().startsWith(root.getCanonicalPath()+File.separator)||!source.isFile())throw new IOException("Original permission-controller metadata APK outside guest root");
                                        System.err.println("KealVM_INTERNAL_ROLE_VISIBILITY role="+role+" candidate="+name+" actual_uid="+uid+" actual_pid="+pid+" original_PMS_selected_role=yes original_live_package_object_identity=yes original_source_sha256="+hash(source)+" scope=constructor_selected_permission_controller_metadata_only permission_grant=no UID_override=no");System.err.flush();return false;
                                    }
                                    if(role.equals("services-extension")){
                                        Field contextField=actualPm.getClass().getDeclaredField("mContext");contextField.setAccessible(true);android.content.Context context=(android.content.Context)contextField.get(actualPm);
                                        int resource=context.getResources().getIdentifier("config_servicesExtensionPackage","string","android");if(resource==0)throw new IOException("Original services-extension resource missing");String configured=context.getString(resource);
                                        Field packages=actualPm.getClass().getDeclaredField("mPackages");packages.setAccessible(true);
                                        if(name.equals(configured)&&((Map<?,?>)packages.get(actualPm)).get(name)==pkg){
                                            File source=new File((String)Class.forName("com.android.server.pm.pkg.AndroidPackage").getMethod("getBaseApkPath").invoke(pkg)).getCanonicalFile();
                                            if(!source.getPath().startsWith(root.getCanonicalPath()+File.separator)||!source.isFile())throw new IOException("Original configured role source outside guest root");
                                            System.err.println("KealVM_INTERNAL_ROLE_VISIBILITY role="+role+" candidate="+name+" actual_uid="+uid+" actual_pid="+pid+" original_framework_resource="+resource+" original_live_package_object_identity=yes original_source_sha256="+hash(source)+" scope=original_PMS_constructor_local_live_client public_filter_unchanged=yes package_inventory_unchanged=yes permission_grant=no UID_override=no system_package_check=original_PMS");System.err.flush();return false;
                                        }
                                        return method.invoke(actualFilter,args);
                                    }
                                    android.content.Intent intent;String type=null;long flags=0x1c0000L;
                                    if(role.equals("installer")){type="application/vnd.android.package-archive";intent=new android.content.Intent("android.intent.action.INSTALL_PACKAGE").addCategory("android.intent.category.DEFAULT").setDataAndType(android.net.Uri.parse("content://com.example/foo.apk"),type);}
                                    else if(role.equals("uninstaller"))intent=new android.content.Intent("android.intent.action.UNINSTALL_PACKAGE").addCategory("android.intent.category.DEFAULT").setData(android.net.Uri.fromParts("package","foo.bar",null));
                                    else if(role.equals("permission-controller"))intent=new android.content.Intent("android.intent.action.MANAGE_PERMISSIONS").addCategory("android.intent.category.DEFAULT");
                                    else if(role.equals("storage-manager")){intent=new android.content.Intent("android.os.storage.action.MANAGE_STORAGE");flags=0x1c0200L;}
                                    else if(role.equals("setup-wizard")){intent=new android.content.Intent("android.intent.action.MAIN").addCategory("android.intent.category.SETUP_WIZARD");flags=0x1c0200L;}
                                    else if(role.equals("sdk-sandbox"))intent=new android.content.Intent("com.android.sdksandbox.SdkSandboxService");
                                    else throw new IOException("Unsupported internal role");
                                    Method query=originalQuery;
                                    if(role.equals("sdk-sandbox")){query=Class.forName("com.android.server.pm.resolution.ComponentResolverApi").getDeclaredMethod("queryServices",Class.forName("com.android.server.pm.Computer"),android.content.Intent.class,String.class,long.class,int.class);query.setAccessible(true);}
                                    List<?> matches=(List<?>)query.invoke(resolver,actualComputer,intent,type,flags,0);
                                    if(matches!=null)for(Object item:matches){
                                        android.content.pm.ResolveInfo ri=(android.content.pm.ResolveInfo)item;
                                        android.content.pm.ComponentInfo component=role.equals("sdk-sandbox")?ri.serviceInfo:ri.activityInfo;
                                        if(component!=null&&name.equals(component.packageName)&&component.applicationInfo.uid==id){
                                            File source=new File(component.applicationInfo.sourceDir).getCanonicalFile();
                                            if(!source.getPath().startsWith(root.getCanonicalPath()+File.separator)||!source.isFile()||Files.isSymbolicLink(source.toPath()))throw new IOException("Original role source outside actual guest root");
                                            System.err.println("KealVM_INTERNAL_ROLE_VISIBILITY role="+role+" candidate="+name+" actual_uid="+uid+" actual_pid="+pid+" original_raw_resolver_matches="+matches.size()+" original_source_sha256="+hash(source)+" scope=original_PMS_constructor_local_live_client public_filter_unchanged=yes package_inventory_unchanged=yes permission_grant=no UID_override=no privileged_candidate_check=original_PMS");System.err.flush();return false;
                                        }
                                    }
                                }
                            }
                            return method.invoke(actualFilter,args);
                        }catch(InvocationTargetException error){throw error.getCause();}
                    });
                    if(liveField.get(actualPm)!=live||target.get(live)!=original)throw new IOException("Live visibility client changed during installation");
                    Field global=pm.getClass().getDeclaredField("mAppsFilter");global.setAccessible(true);if(global.get(pm)!=original)throw new IOException("Original live/global filter identity mismatch");
                    target.set(live,adapter);internalRoleFilterClient=adapter;adapted.add(new Object[]{live,adapter,original});last=live;
                    System.err.println("KealVM_INTERNAL_ROLE_CLIENT_INSTALLED original_global_filter_unchanged=yes actual_uid="+uid+" no_package_added=yes no_permission_granted=yes temporary_constructor_scope=yes");System.err.flush();
                    if(packagePublished)retainExactWifiFilter=true;
                }
                System.err.println("KealVM_INTERNAL_ROLE_CLIENT_WINDOW_EXPIRED no_ready_claim=yes");
            }catch(Throwable error){System.err.println("KealVM_INTERNAL_ROLE_CLIENT_FAILED no_ready_claim=yes");error.printStackTrace(System.err);System.err.flush();}
            finally {
                if(!retainExactWifiFilter&&restoreField!=null)for(Object[] entry:adapted)try{if(restoreField.get(entry[0])==entry[1])restoreField.set(entry[0],entry[2]);}catch(Throwable error){System.err.println("KealVM_INTERNAL_ROLE_CLIENT_RESTORE_FAILED");error.printStackTrace(System.err);}
                if(!adapted.isEmpty()){System.err.println(retainExactWifiFilter?"KealVM_INTERNAL_ROLE_CLIENT_RETAINED constructor_role_queries_only=yes other_calls_delegate_original=yes original_global_filter_unchanged=yes":"KealVM_INTERNAL_ROLE_CLIENT_RESTORED count="+adapted.size()+" original_global_filter_unchanged=yes");System.err.flush();}
            }
        },"keal_vm-internal-role-client");installer.setDaemon(true);installer.start();
    }
    /** Private-runtime internal read client: evaluate the read-only Settings->UMS self query via
     * original AMS's PID-aware self-process rule, NOT a stored package grant.
     * This is an explicit internal self-access policy adapter, not the normal
     * UID-only package permission policy; all nonmatching calls delegate.
     */
    static final class SettingsSelfReadGate {
        static boolean permits(boolean main,boolean selfPid,boolean selfUid,boolean targetUid,boolean unpublished,int device,String method,String permission,StackTraceElement[] frames){
            return permits(main,false,selfPid,selfUid,targetUid,unpublished,device,method,permission,frames);
        }
        static boolean permits(boolean main,boolean originalPackageThread,boolean selfPid,boolean selfUid,boolean targetUid,boolean unpublished,int device,String method,String permission,StackTraceElement[] frames){
            if((!main&&!originalPackageThread)||!selfPid||!selfUid||!targetUid||device!=0||!"checkUidPermission".equals(method)||!"android.permission.MANAGE_USERS".equals(permission))return false;
            boolean userRead=false,settingsRead=false,constructor=false,componentCheck=false,overlayRead=false,bootstrap=false,packageWrite=false,packageDispatch=false,rollbackConstructor=false,rollbackStart=false,coreStart=false,serviceStart=false,userHandles=false,userManagerRead=false;
            for(StackTraceElement frame:frames){
                String klass=frame.getClassName(),operation=frame.getMethodName();
                if(klass.equals("com.android.server.pm.UserManagerService")){
                    if(operation.equals("getUsers"))userRead=true;
                    if(operation.startsWith("create")||operation.startsWith("remove")||operation.startsWith("set")||operation.startsWith("grant"))return false;
                }
                if(klass.equals("com.android.server.pm.Settings")&&operation.equals("getUsers"))settingsRead=true;
                if(klass.equals("com.android.server.om.OverlayManagerService")&&operation.equals("initIfNeeded"))overlayRead=true;
                if(klass.equals("com.android.server.SystemServer")&&operation.equals("startBootstrapServices"))bootstrap=true;
                if(klass.equals("com.android.server.pm.PackageManagerService")){
                    if(operation.equals("<init>"))constructor=true;
                    if(operation.equals("writeSettings"))packageWrite=true;
                }
                if(klass.equals("com.android.server.pm.PackageHandler")&&operation.equals("doHandleMessage"))packageDispatch=true;
                if(klass.equals("com.android.server.rollback.RollbackManagerServiceImpl")&&operation.equals("<init>"))rollbackConstructor=true;
                if(klass.equals("com.android.server.rollback.RollbackManagerService")&&operation.equals("onStart"))rollbackStart=true;
                if(klass.equals("com.android.server.SystemServer")&&operation.equals("startCoreServices"))coreStart=true;
                if(klass.equals("com.android.server.SystemServiceManager")&&operation.equals("startService"))serviceStart=true;
                if(klass.equals("android.os.UserManager")&&operation.equals("getUserHandles"))userHandles=true;
                if(klass.equals("android.os.UserManager")&&operation.equals("getUsers"))userManagerRead=true;
                if(klass.equals("android.app.ActivityManager")&&operation.equals("checkComponentPermission"))componentCheck=true;
            }
            return userRead&&componentCheck&&((main&&settingsRead&&constructor&&unpublished)||(main&&overlayRead&&bootstrap)||(main&&!unpublished&&rollbackConstructor&&rollbackStart&&coreStart&&serviceStart&&userHandles&&userManagerRead)||(originalPackageThread&&settingsRead&&packageWrite&&packageDispatch));
        }
    }
    /** Observed original PinnerService startup configuration read.
     * PinnerService$PinnerHandler runs on the original BackgroundThread and
     * handlePinOnStart -> refreshPinAnonConfig reads one DeviceConfig long
     * ("pin_shared_anon_size" in namespace "runtime_native"). Bytecode check:
     * refreshPinAnonConfig performs a single DeviceConfigInterface.getLong and
     * no write. Only this exact read stack on the real BackgroundThread handler
     * is adapted. */
    static final class PinnerConfigReadGate {
        static boolean permits(boolean actualThread,boolean selfPid,boolean selfUid,boolean owner,int uid,int queryUid,String method,String pkg,StackTraceElement[] frames){
            if(!actualThread||!selfPid||!selfUid||!owner||uid<=0||queryUid!=uid||!"checkPackage".equals(method)||!"android".equals(pkg)||frames==null)return false;
            String[] required={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#resolveCallingPackage","com.android.providers.settings.SettingsProvider#reportDeviceConfigAccess","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringsForPrefixStripPrefix","android.provider.Settings$NameValueCache#-$$Nest$mgetStringsForPrefixStripPrefix","android.provider.Settings$Config#getStrings","android.provider.Settings$Config#getStrings","android.provider.SettingsConfigDataStore#getProperties","android.provider.DeviceConfig#getPropertiesWithoutOverrides","android.provider.DeviceConfig#getProperties","android.provider.DeviceConfig#getProperty","android.provider.DeviceConfig#getLong","android.provider.DeviceConfigInterface$1#getLong","com.android.server.pinner.PinnerService#refreshPinAnonConfig","com.android.server.pinner.PinnerService#handlePinOnStart","com.android.server.pinner.PinnerService#-$$Nest$mhandlePinOnStart","com.android.server.pinner.PinnerService$PinnerHandler#handleMessage","android.os.Handler#dispatchMessage","android.os.Looper#loopOnce","android.os.Looper#loop","android.os.HandlerThread#run"};
            int next=0;
            for(StackTraceElement frame:frames){
                if(frame==null)return false;
                String c=frame.getClassName(),m=frame.getMethodName();
                if((c.equals("com.android.providers.settings.SettingsProvider")||c.equals("android.provider.DeviceConfig"))&&(m.startsWith("put")||m.startsWith("set")||m.startsWith("delete")||m.startsWith("reset")||m.startsWith("insert")||m.startsWith("update")||m.startsWith("mutate")))return false;
                if(next<required.length&&required[next]!=null&&required[next].equals(c+"#"+m))next++;
            }
            return next==required.length;
        }
    }

    /** Observed original SystemServer.startOtherServices bootstrap query.
     * ProfcollectForwardingService.enabled() (line 141) performs exactly one
     * read-only DeviceConfig.getBoolean("profcollect_native_boot","enabled",
     * false) plus one SystemProperties.getBoolean read. Bytecode of enabled()
     * is 23 code units: DeviceConfig.getBoolean, SystemProperties.getBoolean,
     * return. There is no put/set/delete/insert/update/mutate call anywhere on
     * this stack. Only this exact read-only stack on the real SystemServer main
     * thread is adapted; every other caller still reaches the original AppOps
     * service, and no permission, package or UID is modified. */
    static final class ProfcollectConfigReadGate {
        static boolean permits(boolean systemServerMain,boolean selfPid,boolean selfUid,boolean owner,int uid,int queryUid,String method,String pkg,StackTraceElement[] frames){
            if(!systemServerMain||!selfPid||!selfUid||!owner||uid<=0||queryUid!=uid||!"checkPackage".equals(method)||!"android".equals(pkg)||frames==null)return false;
            String[] required={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#resolveCallingPackage","com.android.providers.settings.SettingsProvider#reportDeviceConfigAccess","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringsForPrefixStripPrefix","android.provider.Settings$NameValueCache#-$$Nest$mgetStringsForPrefixStripPrefix","android.provider.Settings$Config#getStrings","android.provider.Settings$Config#getStrings","android.provider.SettingsConfigDataStore#getProperties","android.provider.DeviceConfig#getPropertiesWithoutOverrides","android.provider.DeviceConfig#getProperties","android.provider.DeviceConfig#getProperty","android.provider.DeviceConfig#getBoolean","com.android.server.profcollect.ProfcollectForwardingService#enabled","com.android.server.SystemServer#startOtherServices","com.android.server.SystemServer#run","com.android.server.SystemServer#main"};
            int next=0;
            for(StackTraceElement frame:frames){
                if(frame==null)return false;
                String c=frame.getClassName(),m=frame.getMethodName();
                if((c.equals("com.android.providers.settings.SettingsProvider")||c.equals("android.provider.DeviceConfig")||c.equals("android.provider.Settings$Config"))&&(m.startsWith("put")||m.startsWith("set")||m.startsWith("delete")||m.startsWith("reset")||m.startsWith("insert")||m.startsWith("update")||m.startsWith("mutate")))return false;
                if(next<required.length&&required[next].equals(c+"#"+m))next++;
            }
            return next==required.length;
        }
    }

    /** Observed original WatchlistLoggingHandler periodic aggregation.
     * On the original NetworkWatchlistService ServiceThread,
     * shouldReportNetworkWatchlist reads one Global long
     * ("network_watchlist_last_report_time", default 0). Bytecode check: a
     * single Settings$Global.getLong call and no write. Only this exact stack on
     * the original service thread is adapted. */
    static final class WatchlistReportReadGate {
        static boolean permits(boolean actualThread,boolean selfPid,boolean selfUid,boolean owner,int uid,int queryUid,String method,String pkg,StackTraceElement[] frames){
            if(!actualThread||!selfPid||!selfUid||!owner||uid<=0||queryUid!=uid||!"checkPackage".equals(method)||!"android".equals(pkg)||frames==null)return false;
            String[] required={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow","com.android.providers.settings.SettingsProvider#enforceSettingReadable","com.android.providers.settings.SettingsProvider#getGlobalSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringForUser","android.provider.Settings$Global#getStringForUser","android.provider.Settings$Global#getString","android.provider.Settings$Global#getLong","com.android.server.net.watchlist.WatchlistLoggingHandler#shouldReportNetworkWatchlist","com.android.server.net.watchlist.WatchlistLoggingHandler#tryAggregateRecords","com.android.server.net.watchlist.WatchlistLoggingHandler#handleMessage","android.os.Handler#dispatchMessage","android.os.Looper#loopOnce","android.os.Looper#loop","android.os.HandlerThread#run","com.android.server.ServiceThread#run"};
            int next=0;
            for(StackTraceElement frame:frames){
                if(frame==null)return false;
                String c=frame.getClassName(),m=frame.getMethodName();
                if((c.equals("com.android.providers.settings.SettingsProvider")||c.equals("android.provider.Settings$Global"))&&(m.startsWith("put")||m.startsWith("set")||m.startsWith("delete")||m.startsWith("reset")||m.startsWith("insert")||m.startsWith("update")||m.startsWith("mutate")))return false;
                if(next<required.length&&required[next].equals(c+"#"+m))next++;
            }
            if(next==required.length)return true;
            // The same original aggregation then asks DropBoxManagerService
            // whether its tag is enabled. Bytecode check: isTagEnabled only reads
            // Settings.Global "dropbox:<tag>" and restores the calling identity.
            String[] dropbox={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow","com.android.providers.settings.SettingsProvider#enforceSettingReadable","com.android.providers.settings.SettingsProvider#getGlobalSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringForUser","android.provider.Settings$Global#getStringForUser","android.provider.Settings$Global#getString","com.android.server.DropBoxManagerService#isTagEnabled","com.android.server.DropBoxManagerService$2#isTagEnabled","android.os.DropBoxManager#isTagEnabled","com.android.server.net.watchlist.WatchlistLoggingHandler#tryAggregateRecords","com.android.server.net.watchlist.WatchlistLoggingHandler#handleMessage","android.os.Handler#dispatchMessage","android.os.Looper#loopOnce","android.os.Looper#loop","android.os.HandlerThread#run","com.android.server.ServiceThread#run"};
            next=0;
            for(StackTraceElement frame:frames){
                if(frame==null)return false;
                String c=frame.getClassName(),m=frame.getMethodName();
                if(next<dropbox.length&&dropbox[next].equals(c+"#"+m))next++;
            }
            return next==dropbox.length;
        }
    }

    /** Observed original SettingsRegistry post-write notification read.
     * After the original setting write completes, SettingsProvider$SettingsRegistry
     * .insertSettingLocked line 3370 calls notifySettingChangeForRunningUsers
     * (:3887), which does UserManager.getAliveUsers() -> getUsers() ->
     * IUserManager.getUsers(false,true,false) (UserManagerService.java:1524).
     * Bytecode of UserManagerService.getUsers(Z) is only:
     *   const/4 v0,#1 ; invoke-virtual getUsers(ZZZ)
     * and getUsers(ZZZ) is only:
     *   const-string "query users"
     *   checkCreateUsersPermission("query users")
     *   getUsersInternal(ZZZ)
     * checkCreateUsersPermission -> hasCreateUsersPermission ->
     * hasManageUsersOrPermission -> Binder.getCallingUid ->
     * hasManageUsersPermission(uid), which is
     *   UserHandle.isSameApp(uid,1000) || hasPermissionGranted(MANAGE_USERS,uid)
     * so it is a pure caller-identity gate with no other semantics.
     * The original platform already exposes the same enumeration without that
     * gate for in-process system_server callers:
     * UserManagerService$LocalService.getUsers(ZZZ) (0x39550c) is only
     *   invoke-static -$$Nest$mgetUsersInternal ; return
     * i.e. the identical getUsersInternal call with no permission check, and it
     * is what UserManagerInternal.getUsers publishes. Only this exact observed
     * post-write notification read stack is served through that original
     * internal API. Every other caller and every other method still reaches the
     * original IUserManager binder, so the caller-identity gate remains in force
     * everywhere else. No user is created, removed, modified or renamed; no
     * permission is granted and no UID is changed. */
    static final class ProviderRunningUsersQueryGate {
        static boolean permits(boolean actualThread,boolean selfPid,boolean selfUid,boolean owner,String method,int count,StackTraceElement[] frames){
            if(!actualThread||!selfPid||!selfUid||!owner||!"getUsers".equals(method)||count!=3||frames==null)return false;
            String[] required={"android.os.UserManager#getUsers","android.os.UserManager#getAliveUsers","com.android.providers.settings.SettingsProvider$SettingsRegistry#notifySettingChangeForRunningUsers","com.android.providers.settings.SettingsProvider$SettingsRegistry#notifyForSettingsChange","com.android.providers.settings.SettingsProvider$SettingsRegistry#insertSettingLocked","com.android.providers.settings.SettingsProvider$SettingsRegistry#insertSettingLocked","com.android.providers.settings.SettingsProvider#mutateGlobalSetting","com.android.providers.settings.SettingsProvider#insertGlobalSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#putStringForUser","android.provider.Settings$Global#putStringForUser","android.provider.Settings$Global#putString","android.provider.Settings$Global#putLong","com.android.server.net.watchlist.WatchlistLoggingHandler#tryAggregateRecords","com.android.server.net.watchlist.WatchlistLoggingHandler#handleMessage","android.os.Handler#dispatchMessage","android.os.Looper#loopOnce","android.os.Looper#loop","android.os.HandlerThread#run","com.android.server.ServiceThread#run"};
            int next=0;
            for(StackTraceElement frame:frames){
                if(frame==null)return false;
                if(next<required.length&&required[next].equals(frame.getClassName()+"#"+frame.getMethodName()))next++;
            }
            return next==required.length;
        }
    }

    /** Observed original DevicePolicyManagerService policy-version upgrade
     * read during DevicePolicyManagerService.<init> (:2170): DpmsUpgradeDataProvider
     * .getUsersForUpgrade (:3817) -> PolicyVersionUpgrader.upgradePolicy (:79)
     * -> UserManager.getUsers() -> IUserManager.getUsers(false,true,false)
     * (UserManagerService.java:1524). Identical caller-identity gate as the
     * watchlist post-write stack (checkCreateUsersPermission), but reached on
     * the SystemServer main thread during DPM construction. Served by the same
     * original UserManagerInternal.getUsers API, which calls
     * getUsersInternal without the permission check. Read-only enumeration:
     * no user is created, removed, modified or renamed; no permission or UID
     * is changed and the caller-identity gate stays in force everywhere else. */
    static final class DevicePolicyUpgradeUsersQueryGate {
        static boolean permits(boolean mainThread,boolean selfPid,boolean selfUid,boolean owner,String method,int count,StackTraceElement[] frames){
            if(!mainThread||!selfPid||!selfUid||!owner||!"getUsers".equals(method)||count!=3||frames==null)return false;
            String[] required={"android.os.UserManager#getUsers","android.os.UserManager#getUsers","com.android.server.devicepolicy.DevicePolicyManagerService$DpmsUpgradeDataProvider#getUsersForUpgrade","com.android.server.devicepolicy.PolicyVersionUpgrader#upgradePolicy","com.android.server.devicepolicy.DevicePolicyManagerService#performPolicyVersionUpgrade","com.android.server.devicepolicy.DevicePolicyManagerService#<init>","com.android.server.devicepolicy.DevicePolicyManagerService$Lifecycle#<init>"};
            int next=0;
            for(StackTraceElement frame:frames){
                if(frame==null)return false;
                String c=frame.getClassName(),m=frame.getMethodName();
                if((c.equals("com.android.server.pm.UserManagerService")||c.equals("com.android.server.pm.UserManager"))&&(m.startsWith("set")||m.startsWith("create")||m.startsWith("remove")||m.startsWith("grant")||m.startsWith("revoke")||m.startsWith("delete")))return false;
                if(next<required.length&&required[next].equals(c+"#"+m))next++;
            }
            return next==required.length;
        }
    }

    /** Exact read-only DPM owner-state startup query. UserManager.getAliveUsers()
     * calls getUsers(true,true,true); Owners.load uses only the resulting user IDs
     * to load existing owner state. The original UserManagerInternal.getUsers API
     * performs the same getUsersInternal enumeration without the binder caller gate.
     * This is limited to the exact SystemServer main-thread constructor stack and
     * does not grant a permission, modify users or bypass any unrelated call. */
    /** Exact framework self-attribution check for WiFi's real subscription-listener
     * registration. This is not a permission grant: only AppOps.checkPackage for
     * the framework package on this one original TelephonyRegistry call is adapted.
     * TelephonyRegistry's later permission/AppOps checks remain the original ones. */
    static final class WifiTelephonyAttributionGate {
        static boolean permits(boolean main,boolean selfPid,boolean selfUid,boolean owner,String method,Object[] args,StackTraceElement[] frames){
            if(!main||!selfPid||!selfUid||!owner||!"checkPackage".equals(method)||args==null||args.length!=2||!(args[0] instanceof Integer)||((Integer)args[0])<=0||!"android".equals(args[1])||frames==null)return false;
            String[] required={"android.app.AppOpsManager#checkPackage","com.android.server.TelephonyRegistry#addOnSubscriptionsChangedListener","android.telephony.TelephonyRegistryManager#addOnSubscriptionsChangedListener","android.telephony.SubscriptionManager#addOnSubscriptionsChangedListener","com.android.server.wifi.WifiCarrierInfoManager#<init>","com.android.server.wifi.WifiInjector#<init>","com.android.server.wifi.WifiService#<init>","com.android.server.SystemServiceManager#startService","com.android.server.SystemServiceManager#startServiceFromJar","com.android.server.SystemServer#startOtherServices"};
            int next=0;for(StackTraceElement frame:frames){if(frame==null)return false;String c=frame.getClassName(),m=frame.getMethodName();if((c.equals("com.android.server.TelephonyRegistry")||c.equals("android.telephony.SubscriptionManager"))&&(m.startsWith("remove")||m.startsWith("set")||m.startsWith("update")))return false;if(next<required.length&&required[next].equals(c+"#"+m))next++;}
            return next==required.length;
        }
    }
    private static void installWifiTelephonyAppOpsClient(){
        final Thread systemServerMain=Thread.currentThread();final int pid=android.os.Process.myPid(),uid=android.os.Process.myUid();
        Thread watcher=new Thread(()->{
            try {
                Class<?> serviceManager=Class.forName("android.os.ServiceManager");Method lookup=serviceManager.getDeclaredMethod("checkService",String.class);
                Class<?> appOpsType=Class.forName("android.app.AppOpsManager"),opsType=Class.forName("com.android.internal.app.IAppOpsService");
                Class<?> opsStub=Class.forName("com.android.internal.app.IAppOpsService$Stub");Method asInterface=opsStub.getDeclaredMethod("asInterface",IBinder.class);
                Method appOpsService=appOpsType.getDeclaredMethod("checkPackage",int.class,String.class);
                long deadline=System.nanoTime()+300000000000L;
                while(System.nanoTime()<deadline){
                    IBinder registryBinder=(IBinder)lookup.invoke(null,"telephony.registry");if(registryBinder==null){Thread.sleep(10);continue;}
                    if(!registryBinder.getClass().getName().equals("com.android.server.TelephonyRegistry"))throw new IOException("Original local TelephonyRegistry owner unexpected: "+registryBinder.getClass().getName());
                    Object registry=registryBinder;
                    Field managerField=registry.getClass().getDeclaredField("mAppOps");managerField.setAccessible(true);Object manager=managerField.get(registry);
                    if(manager==null||!appOpsType.isInstance(manager))throw new IOException("Original TelephonyRegistry AppOpsManager unavailable");
                    Field serviceField=appOpsType.getDeclaredField("mService");serviceField.setAccessible(true);Object original=serviceField.get(manager);
                    IBinder appOpsBinder=(IBinder)lookup.invoke(null,"appops");if(appOpsBinder==null){Thread.sleep(10);continue;}
                    Object appOpsOwner=asInterface.invoke(null,appOpsBinder);
                    if(appOpsOwner!=original||!opsType.isInstance(original))throw new IOException("TelephonyRegistry AppOps owner differs from registered original service");
                    if(Proxy.isProxyClass(original.getClass()))throw new IOException("Unexpected preexisting TelephonyRegistry AppOps client");
                    Object adapter=Proxy.newProxyInstance(opsType.getClassLoader(),new Class<?>[]{opsType},(proxy,method,args)->{
                        if(method.getDeclaringClass()==Object.class){if(method.getName().equals("toString"))return "KealVMExactWifiTelephonyAppOpsClient";if(method.getName().equals("hashCode"))return System.identityHashCode(proxy);if(method.getName().equals("equals"))return proxy==args[0];}
                        try {
                            boolean actualOwner=lookup.invoke(null,"telephony.registry")==registryBinder&&managerField.get(registry)==manager&&serviceField.get(manager)==proxy&&lookup.invoke(null,"appops")==appOpsBinder;
                            if(WifiTelephonyAttributionGate.permits(Thread.currentThread()==systemServerMain,Binder.getCallingPid()==pid,Binder.getCallingUid()==uid,actualOwner,method.getName(),args,Thread.currentThread().getStackTrace())){
                                if(!(method.getReturnType()==Integer.TYPE||method.getReturnType()==Integer.class))throw new IOException("IAppOpsService.checkPackage return ABI changed");
                                System.err.println("KealVM_WIFI_TELEPHONY_PACKAGE_CHECK_ADAPTED package=android actual_uid="+uid+" actual_core_manifest_uid=1000 exact_original_TelephonyRegistry_listener_registration=yes subsequent_TelephonyRegistry_permissions_unchanged=yes appops_service_registration_unchanged=yes no_permission_grant=yes no_UID_override=yes");System.err.flush();return 0;
                            }
                            return method.invoke(original,args);
                        }catch(InvocationTargetException error){throw error.getCause();}
                    });
                    if(serviceField.get(manager)!=original||lookup.invoke(null,"appops")!=appOpsBinder||lookup.invoke(null,"telephony.registry")!=registryBinder)throw new IOException("Original TelephonyRegistry/AppOps owner changed before adapter install");
                    serviceField.set(manager,adapter);wifiTelephonyAppOpsAdapter=adapter;
                    if(serviceField.get(manager)!=adapter||lookup.invoke(null,"telephony.registry")!=registryBinder||lookup.invoke(null,"appops")!=appOpsBinder)throw new IOException("TelephonyRegistry-local AppOps adapter attachment failed");
                    System.err.println("KealVM_WIFI_TELEPHONY_APPOPS_CLIENT_INSTALLED exact_TelephonyRegistry_manager_only=yes original_appops_registered_service_unchanged=yes all_nonmatching_calls_delegate=yes permission_grant=no UID_override=no");System.err.flush();return;
                }
                System.err.println("KealVM_WIFI_TELEPHONY_APPOPS_CLIENT_DEADLINE no_ready_claim=yes");System.err.flush();
            }catch(Throwable error){System.err.println("KealVM_WIFI_TELEPHONY_APPOPS_CLIENT_FAILED no_ready_claim=yes");error.printStackTrace(System.err);System.err.flush();}
        },"keal_vm-wifi-telephony-appops");watcher.setDaemon(true);watcher.start();
    }

    /** The original WifiInjector's NIAP-mode read asks DPM for profile owners;
     * DPM then performs a read-only all-user enumeration after clean identity.
     * Delegate the same three original query flags to UMS's local API, which
     * computes the real list without bypassing the public permission checks. */
    static final class DevicePolicyWifiUsersQueryGate {
        static boolean permits(boolean main,boolean selfPid,boolean selfUid,boolean owner,String method,Object[] args,StackTraceElement[] frames){
            if(!main||!selfPid||!selfUid||!owner||!"getUsers".equals(method)||args==null||args.length!=3||!(args[0] instanceof Boolean)||!(args[1] instanceof Boolean)||!(args[2] instanceof Boolean)||frames==null)return false;
            String[] required={"android.os.UserManager#getUsers","android.os.UserManager#getUsers","com.android.server.devicepolicy.DevicePolicyManagerService#lambda$getProfileOwnerOfOrganizationOwnedDeviceLocked$83","com.android.server.devicepolicy.DevicePolicyManagerService$$ExternalSyntheticLambda17#getOrThrow","android.os.Binder#withCleanCallingIdentity","com.android.server.devicepolicy.DevicePolicyManagerService$Injector#binderWithCleanCallingIdentity","com.android.server.devicepolicy.DevicePolicyManagerService#getProfileOwnerOfOrganizationOwnedDeviceLocked","com.android.server.devicepolicy.DevicePolicyManagerService#getDeviceOwnerOrProfileOwnerOfOrganizationOwnedDeviceLocked","com.android.server.devicepolicy.DevicePolicyManagerService#isCommonCriteriaModeEnabled","android.app.admin.DevicePolicyManager#isCommonCriteriaModeEnabled","com.android.server.wifi.FrameworkFacade#isNiapModeOn","com.android.server.wifi.WifiInjector#<init>","com.android.server.wifi.WifiService#<init>","com.android.server.SystemServiceManager#startService","com.android.server.SystemServiceManager#startServiceFromJar","com.android.server.SystemServer#startOtherServices"};
            int next=0;for(StackTraceElement frame:frames){if(frame==null)return false;String c=frame.getClassName(),m=frame.getMethodName();if((c.equals("com.android.server.devicepolicy.DevicePolicyManagerService")||c.equals("android.os.UserManager"))&&(m.startsWith("create")||m.startsWith("remove")||m.startsWith("set")||m.startsWith("grant")))return false;if(next<required.length&&required[next].equals(c+"#"+m))next++;}
            return next==required.length;
        }
    }

    static final class DevicePolicyOwnersAliveUsersGate {
        static boolean permits(boolean mainThread,boolean selfPid,boolean selfUid,boolean owner,String method,Object[] args,StackTraceElement[] frames){
            if(!mainThread||!selfPid||!selfUid||!owner||!"getUsers".equals(method)||args==null||args.length!=3||frames==null)return false;
            if(!Boolean.TRUE.equals(args[0])||!Boolean.TRUE.equals(args[1])||!Boolean.TRUE.equals(args[2]))return false;
            String[] required={"android.os.UserManager#getUsers","android.os.UserManager#getAliveUsers","com.android.server.devicepolicy.Owners#load","com.android.server.devicepolicy.DevicePolicyManagerService#loadOwners","com.android.server.devicepolicy.DevicePolicyManagerService#<init>","com.android.server.devicepolicy.DevicePolicyManagerService#<init>","com.android.server.devicepolicy.DevicePolicyManagerService$Lifecycle#<init>"};
            int next=0;
            for(StackTraceElement frame:frames){
                if(frame==null)return false;
                String c=frame.getClassName(),m=frame.getMethodName();
                if((c.equals("com.android.server.pm.UserManagerService")||c.equals("com.android.server.pm.UserManager"))&&(m.startsWith("set")||m.startsWith("create")||m.startsWith("remove")||m.startsWith("grant")||m.startsWith("revoke")||m.startsWith("delete")))return false;
                if(next<required.length&&required[next].equals(c+"#"+m))next++;
            }
            return next==required.length;
        }
    }

    /** Observed original WatchlistLoggingHandler periodic aggregation write.
     * After the original isSettingRestrictedForUser predicate returns false
     * (not restricted), SettingsProvider.mutateGlobalSetting line 1556 calls
     * ContentProvider.getCallingPackage(), which through
     * getCallingAttributionSource() reaches AppOpsManager.checkPackage(uid,
     * "android"). The real original package attribution for this app UID is
     * the same situation already adapted for read-only system-server stacks.
     * Bytecode of mutateGlobalSetting: enforceHasAtLeastOnePermission(
     * WRITE_SECURE_SETTINGS); resolveCallingUserIdEnforcingPermissions;
     * isSettingRestrictedForUser; getCallingPackage(); then the wrapped
     * SettingsRegistry update for the single key
     * "network_watchlist_last_report_time". Only this exact observed
     * putLong write stack on the real NetworkWatchlistService thread is
     * adapted; every other write stack and every other caller still reaches
     * the original AppOps service unchanged, no permission is granted, no
     * UID is changed and no setting value is invented. */
    static final class WatchlistGlobalWritePackageGate {
        static boolean permits(boolean actualThread,boolean selfPid,boolean selfUid,boolean owner,int uid,int queryUid,String method,String pkg,StackTraceElement[] frames){
            if(!actualThread||!selfPid||!selfUid||!owner||uid<=0||queryUid!=uid||!"checkPackage".equals(method)||!"android".equals(pkg)||frames==null)return false;
            String[] required={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#mutateGlobalSetting","com.android.providers.settings.SettingsProvider#insertGlobalSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#putStringForUser","android.provider.Settings$Global#putStringForUser","android.provider.Settings$Global#putString","android.provider.Settings$Global#putLong","com.android.server.net.watchlist.WatchlistLoggingHandler#tryAggregateRecords","com.android.server.net.watchlist.WatchlistLoggingHandler#handleMessage","android.os.Handler#dispatchMessage","android.os.Looper#loopOnce","android.os.Looper#loop","android.os.HandlerThread#run","com.android.server.ServiceThread#run"};
            int next=0;
            for(StackTraceElement frame:frames){
                if(frame==null)return false;
                if(next<required.length&&required[next].equals(frame.getClassName()+"#"+frame.getMethodName()))next++;
            }
            return next==required.length;
        }
    }

    /** Observed original NetworkWatchlistService construction path.
     * NetworkWatchlistService.<init> creates WatchlistLoggingHandler, whose
     * constructor calls UserManager.getPrimaryUser(). That call reaches
     * UserManagerService.hasManageUsersPermission(), which for a non-system UID
     * asks IPermissionManager for android.permission.MANAGE_USERS. Bytecode
     * check: UserManagerService.getPrimaryUser only reads mUsers and returns the
     * primary UserInfo; there is no create/remove/set/grant call on this stack.
     * This gate matches that exact read-only stack only. */
    static final class PrimaryUserReadGate {
        static boolean permits(boolean main,boolean selfPid,boolean selfUid,boolean targetUid,boolean published,int device,String method,String permission,StackTraceElement[] frames){
            if(!main||!selfPid||!selfUid||!targetUid||!published||device!=0||!"checkUidPermission".equals(method)||!"android.permission.MANAGE_USERS".equals(permission)||frames==null)return false;
            String[] required={"android.app.ActivityManager#checkComponentPermission","android.app.ActivityManager#checkComponentPermission","com.android.server.pm.UserManagerService#hasPermissionGranted","com.android.server.pm.UserManagerService#hasManageUsersPermission","com.android.server.pm.UserManagerService#hasManageUsersPermission","com.android.server.pm.UserManagerService#checkManageUsersPermission","com.android.server.pm.UserManagerService#getPrimaryUser","android.os.UserManager#getPrimaryUser","com.android.server.net.watchlist.WatchlistLoggingHandler#getPrimaryUserId","com.android.server.net.watchlist.WatchlistLoggingHandler#<init>","com.android.server.net.watchlist.NetworkWatchlistService#<init>","com.android.server.net.watchlist.NetworkWatchlistService$Lifecycle#onStart","com.android.server.SystemServiceManager#startService","com.android.server.SystemServer#startOtherServices"};
            int next=0;
            for(StackTraceElement frame:frames){
                if(frame==null)return false;
                String c=frame.getClassName(),m=frame.getMethodName();
                if(c.equals("com.android.server.pm.UserManagerService")&&(m.startsWith("create")||m.startsWith("remove")||m.startsWith("set")||m.startsWith("grant")))return false;
                if(next<required.length&&required[next].equals(c+"#"+m))next++;
            }
            return next==required.length;
        }
    }

    /** First-boot original allowlist computation needs read-only user type
     * metadata before publishing PMS. Retain the exact original AMS PID-self
     * permission check; never grant a UID permission or mutate a user. */
    static final class AllowlistUserReadGate {
        static boolean permits(boolean main,boolean selfPid,boolean selfUid,boolean targetUid,boolean unpublished,int device,String method,String permission,StackTraceElement[] frames){
            if(!main||!selfPid||!selfUid||!targetUid||!unpublished||device!=0||!"checkUidPermission".equals(method)||!"android.permission.MANAGE_USERS".equals(permission)||frames==null)return false;
            boolean user=false,check=false,installable=false,whitelist=false,userInstall=false,pmInstall=false,pmMain=false,bootstrap=false,component=false;
            for(StackTraceElement frame:frames){String klass=frame.getClassName(),op=frame.getMethodName();
                if(klass.equals("com.android.server.pm.UserManagerService")){
                    if(op.equals("getUserInfo"))user=true;
                    if(op.equals("checkQueryOrCreateUsersPermission"))check=true;
                    if(op.equals("installWhitelistedSystemPackages"))userInstall=true;
                    if(op.startsWith("create")||op.startsWith("remove")||op.startsWith("set")||op.startsWith("grant"))return false;
                }
                if(klass.equals("com.android.server.pm.UserSystemPackageInstaller")){
                    if(op.equals("getInstallablePackagesForUserId"))installable=true;
                    if(op.equals("installWhitelistedSystemPackages"))whitelist=true;
                }
                if(klass.equals("com.android.server.pm.PackageManagerService")){
                    if(op.equals("installAllowlistedSystemPackages"))pmInstall=true;
                    if(op.equals("main"))pmMain=true;
                }
                if(klass.equals("com.android.server.SystemServer")&&op.equals("startBootstrapServices"))bootstrap=true;
                if(klass.equals("android.app.ActivityManager")&&op.equals("checkComponentPermission"))component=true;
            }
            return user&&check&&installable&&whitelist&&userInstall&&pmInstall&&pmMain&&bootstrap&&component;
        }
    }
    /** Query only: SettingsProvider's original first settings migration needs
     * actual alive user metadata. Stored permissions and public UMS unchanged. */
    static final class ProviderUserReadGate {
        static boolean permits(boolean main,boolean selfPid,boolean selfUid,boolean targetUid,boolean published,int device,String method,String permission,StackTraceElement[] frames){
            if(!main||!selfPid||!selfUid||!targetUid||!published||device!=0||!"checkUidPermission".equals(method)||!"android.permission.MANAGE_USERS".equals(permission)||frames==null)return false;
            boolean user=false,alive=false,migrate=false,provider=false,attach=false,install=false,systemProviders=false,helper=false,other=false,component=false;
            for(StackTraceElement frame:frames){String c=frame.getClassName(),op=frame.getMethodName();
                if(c.equals("com.android.server.pm.UserManagerService")){
                    if(op.equals("getUsers"))user=true;
                    if(op.startsWith("create")||op.startsWith("remove")||op.startsWith("set")||op.startsWith("grant"))return false;
                }
                if(c.equals("android.os.UserManager")&&op.equals("getAliveUsers"))alive=true;
                if(c.equals("com.android.providers.settings.SettingsProvider$SettingsRegistry")&&op.equals("migrateAllLegacySettingsIfNeededLocked"))migrate=true;
                if(c.equals("com.android.providers.settings.SettingsProvider")&&op.equals("onCreate"))provider=true;
                if(c.equals("android.content.ContentProvider")&&op.equals("attachInfo"))attach=true;
                if(c.equals("android.app.ActivityThread")){if(op.equals("installProvider"))install=true;if(op.equals("installSystemProviders"))systemProviders=true;}
                if(c.equals("com.android.server.am.ContentProviderHelper")&&op.equals("installSystemProviders"))helper=true;
                if(c.equals("com.android.server.SystemServer")&&op.equals("startOtherServices"))other=true;
                if(c.equals("android.app.ActivityManager")&&op.equals("checkComponentPermission"))component=true;
            }
            return user&&alive&&migrate&&provider&&attach&&install&&systemProviders&&helper&&other&&component;
        }
    }
    /** Exact original SettingsProvider.onCreate direct alive-user query;
     * excludes migration/registry frames, which have their own read gate. */
    static final class ProviderOnCreateReadGate {
        static boolean permits(boolean main,boolean selfPid,boolean selfUid,boolean targetUid,boolean published,int device,String method,String permission,StackTraceElement[] frames){
            if(!main||!selfPid||!selfUid||!targetUid||!published||device!=0||!"checkUidPermission".equals(method)||!"android.permission.MANAGE_USERS".equals(permission)||frames==null)return false;
            boolean user=false,alive=false,provider=false,attach=false,install=false,systemProviders=false,helper=false,other=false,component=false;
            for(StackTraceElement frame:frames){String c=frame.getClassName(),op=frame.getMethodName();
                if(c.equals("com.android.providers.settings.SettingsProvider$SettingsRegistry"))return false;
                if(c.equals("com.android.server.pm.UserManagerService")){
                    if(op.equals("getUsers"))user=true;
                    if(op.startsWith("create")||op.startsWith("remove")||op.startsWith("set")||op.startsWith("grant"))return false;
                }
                if(c.equals("android.os.UserManager")&&op.equals("getAliveUsers"))alive=true;
                if(c.equals("com.android.providers.settings.SettingsProvider")&&op.equals("onCreate"))provider=true;
                if(c.equals("android.content.ContentProvider")&&op.equals("attachInfo"))attach=true;
                if(c.equals("android.app.ActivityThread")){if(op.equals("installProvider"))install=true;if(op.equals("installSystemProviders"))systemProviders=true;}
                if(c.equals("com.android.server.am.ContentProviderHelper")&&op.equals("installSystemProviders"))helper=true;
                if(c.equals("com.android.server.SystemServer")&&op.equals("startOtherServices"))other=true;
                if(c.equals("android.app.ActivityManager")&&op.equals("checkComponentPermission"))component=true;
            }
            return user&&alive&&provider&&attach&&install&&systemProviders&&helper&&other&&component;
        }
    }
    /** Real mkdirs in the App-owned cooperative guest tree. Not a package
     * installer, security boundary, encrypted-storage implementation or chown
     * emulation. Existing data is never removed, chmodded or overwritten. */
    static final class PrivateRuntimeDirectory {
        static File ensure(File root,String relative) throws Exception {
            if(root==null||relative==null||relative.isEmpty()||relative.startsWith("/")||relative.indexOf('\\')>=0)throw new IOException("Unsafe private runtime relative path");
            if(!root.isAbsolute()||!root.equals(root.getCanonicalFile())||Files.isSymbolicLink(root.toPath()))throw new IOException("Private runtime root not canonical");
            android.system.StructStat rootStat=android.system.Os.lstat(root.getPath());
            if(!android.system.OsConstants.S_ISDIR(rootStat.st_mode)||rootStat.st_uid!=android.os.Process.myUid())throw new IOException("Private runtime root not an actual owned directory");
            File current=root;
            for(String part:relative.split("/",-1)){
                if(part.isEmpty()||part.equals(".")||part.equals("..")||part.indexOf('\n')>=0||part.indexOf('\r')>=0||part.indexOf('\0')>=0)throw new IOException("Unsafe private runtime component");
            }
            for(String part:relative.split("/",-1)){
                current=new File(current,part);
                try {android.system.Os.mkdir(current.getPath(),0700);}
                catch(android.system.ErrnoException error){if(error.errno!=android.system.OsConstants.EEXIST)throw error;}
                android.system.StructStat stat=android.system.Os.lstat(current.getPath());
                if(!android.system.OsConstants.S_ISDIR(stat.st_mode)||stat.st_uid!=android.os.Process.myUid())throw new IOException("Private runtime component is symlink/non-directory/foreign owner: "+current);
            }
            return current;
        }
    }
    /** Android-ID initialization needs actual user metadata, not a forged
     * user/Android ID. The original SettingsProvider performs its own mutation;
     * only its nested getUserInfo permission query takes the PID-self route. */
    static final class ProviderAndroidIdReadGate {
        static boolean permits(boolean main,boolean selfPid,boolean selfUid,boolean targetUid,boolean published,int device,String method,String permission,StackTraceElement[] frames){
            if(!main||!selfPid||!selfUid||!targetUid||!published||device!=0||!"checkUidPermission".equals(method)||!"android.permission.MANAGE_USERS".equals(permission)||frames==null)return false;
            boolean user=false,androidUser=false,ensure=false,migrateUser=false,migrateAll=false,provider=false,attach=false,install=false,systemProviders=false,helper=false,other=false,component=false;
            for(StackTraceElement frame:frames){String c=frame.getClassName(),op=frame.getMethodName();
                if(c.equals("com.android.server.pm.UserManagerService")){
                    if(op.equals("getUserInfo"))user=true;
                    if(op.startsWith("create")||op.startsWith("remove")||op.startsWith("set")||op.startsWith("grant"))return false;
                }
                if(c.equals("android.os.UserManager")&&op.equals("getUserInfo"))androidUser=true;
                if(c.equals("com.android.providers.settings.SettingsProvider$SettingsRegistry")){
                    if(op.equals("ensureSecureSettingAndroidIdSetLocked"))ensure=true;
                    if(op.equals("migrateLegacySettingsForUserLocked"))migrateUser=true;
                    if(op.equals("migrateAllLegacySettingsIfNeededLocked"))migrateAll=true;
                }
                if(c.equals("com.android.providers.settings.SettingsProvider")&&op.equals("onCreate"))provider=true;
                if(c.equals("android.content.ContentProvider")&&op.equals("attachInfo"))attach=true;
                if(c.equals("android.app.ActivityThread")){if(op.equals("installProvider"))install=true;if(op.equals("installSystemProviders"))systemProviders=true;}
                if(c.equals("com.android.server.am.ContentProviderHelper")&&op.equals("installSystemProviders"))helper=true;
                if(c.equals("com.android.server.SystemServer")&&op.equals("startOtherServices"))other=true;
                if(c.equals("android.app.ActivityManager")&&op.equals("checkComponentPermission"))component=true;
            }
            return user&&androidUser&&ensure&&migrateUser&&migrateAll&&provider&&attach&&install&&systemProviders&&helper&&other&&component;
        }
    }
    /** Original ensureSettingsForUserLocked nested getUserInfo, no user writes. */
    static final class ProviderEnsureSettingsReadGate {
        static boolean permits(boolean main,boolean selfPid,boolean selfUid,boolean targetUid,boolean published,int device,String method,String permission,StackTraceElement[] frames){
            if(!main||!selfPid||!selfUid||!targetUid||!published||device!=0||!"checkUidPermission".equals(method)||!"android.permission.MANAGE_USERS".equals(permission)||frames==null)return false;
            boolean user=false,androidUser=false,ensure=false,provider=false,attach=false,install=false,systemProviders=false,helper=false,other=false,component=false;
            for(StackTraceElement frame:frames){String c=frame.getClassName(),op=frame.getMethodName();
                if(c.equals("com.android.server.pm.UserManagerService")){
                    if(op.equals("getUserInfo"))user=true;
                    if(op.startsWith("create")||op.startsWith("remove")||op.startsWith("set")||op.startsWith("grant"))return false;
                }
                if(c.equals("android.os.UserManager")&&op.equals("getUserInfo"))androidUser=true;
                if(c.equals("com.android.providers.settings.SettingsProvider$SettingsRegistry")){
                    if(op.equals("ensureSettingsForUserLocked"))ensure=true;
                }
                if(c.equals("com.android.providers.settings.SettingsProvider")&&op.equals("onCreate"))provider=true;
                if(c.equals("android.content.ContentProvider")&&op.equals("attachInfo"))attach=true;
                if(c.equals("android.app.ActivityThread")){if(op.equals("installProvider"))install=true;if(op.equals("installSystemProviders"))systemProviders=true;}
                if(c.equals("com.android.server.am.ContentProviderHelper")&&op.equals("installSystemProviders"))helper=true;
                if(c.equals("com.android.server.SystemServer")&&op.equals("startOtherServices"))other=true;
                if(c.equals("android.app.ActivityManager")&&op.equals("checkComponentPermission"))component=true;
            }
            return user&&androidUser&&ensure&&provider&&attach&&install&&systemProviders&&helper&&other&&component;
        }
    }
    private static boolean isOriginalPackageHandlerThread() throws Exception {
        Class<?> services=Class.forName("com.android.server.LocalServices");Object local=services.getMethod("getService",Class.class).invoke(null,Class.forName("android.content.pm.PackageManagerInternal"));
        if(local==null)return false;
        if(!local.getClass().getName().equals("com.android.server.pm.PackageManagerService$PackageManagerInternalImpl"))throw new IOException("Unexpected package local owner");
        Field owner=local.getClass().getDeclaredField("this$0");owner.setAccessible(true);Object pm=owner.get(local);
        Field handler=pm.getClass().getDeclaredField("mHandler");handler.setAccessible(true);Object actual=handler.get(pm);
        return actual instanceof android.os.Handler&&((android.os.Handler)actual).getLooper().getThread()==Thread.currentThread();
    }
    private static void installInternalUserReadClient() throws Exception {
        final Thread main=Thread.currentThread();final int pid=android.os.Process.myPid(),uid=android.os.Process.myUid();
        Class<?> activity=Class.forName("android.app.ActivityThread"),iface=Class.forName("android.permission.IPermissionManager");
        Field field=activity.getDeclaredField("sPermissionManager");field.setAccessible(true);
        final Method lookup=Class.forName("android.os.ServiceManager").getDeclaredMethod("checkService",String.class);
        final Method asInterface=Class.forName("android.permission.IPermissionManager$Stub").getDeclaredMethod("asInterface",IBinder.class);
        Object adapter=Proxy.newProxyInstance(iface.getClassLoader(),new Class<?>[]{iface},(proxy,method,args)->{
            if(method.getName().equals("toString"))return "KealVMOriginalPIDSelfUserReadClient";
            if(method.getName().equals("hashCode"))return System.identityHashCode(proxy);
            if(method.getName().equals("equals"))return proxy==args[0];
            try {
                IBinder binder=(IBinder)lookup.invoke(null,"permissionmgr");if(binder==null)throw new IllegalStateException("Original permission manager not published");Object original=asInterface.invoke(null,binder);
                // DIAGNOSTIC ONLY: record the real result of the write-permission
                // check that SettingsProvider.mutateGlobalSetting performs before
                // isSettingRestrictedForUser. Observe only: the value is returned
                // unchanged and nothing is granted, cached or overridden.
                try{
                    String probePerm=null;int probeUid=-1;
                    if(args!=null&&"checkUidPermission".equals(method.getName())&&args.length==3&&args[1] instanceof String){probePerm=(String)args[1];probeUid=((Integer)args[0]);}
                    else if(args!=null&&"checkPermission".equals(method.getName())&&args.length==3&&args[0] instanceof String){probePerm=(String)args[0];probeUid=((Integer)args[2]);}
                    if("android.permission.WRITE_SECURE_SETTINGS".equals(probePerm)){
                        Object probeResult=method.invoke(original,args);
                        System.err.println("KealVM_WRITE_SECURE_SETTINGS_PROBE method="+method.getName()+" uid="+probeUid+" self_uid="+uid+" original_result="+probeResult+" observe_only=yes no_grant=no_override=yes");System.err.flush();
                        return probeResult;
                    }
                }catch(InvocationTargetException probeError){throw probeError.getCause();}
                boolean selfRead=false;String selfReadScope="none";
                if(method.getName().equals("checkUidPermission")&&args!=null&&args.length==3){
                    boolean isMain=Thread.currentThread()==main,selfPid=Binder.getCallingPid()==pid,selfUid=Binder.getCallingUid()==uid,targetUid=((Integer)args[0])==uid,unpublished=lookup.invoke(null,"package")==null;
                    StackTraceElement[] stack=Thread.currentThread().getStackTrace();
                    selfRead=SettingsSelfReadGate.permits(isMain,isOriginalPackageHandlerThread(),selfPid,selfUid,targetUid,unpublished,(Integer)args[2],method.getName(),(String)args[1],stack)||PrimaryUserReadGate.permits(isMain,selfPid,selfUid,targetUid,!unpublished,(Integer)args[2],method.getName(),(String)args[1],stack)||AllowlistUserReadGate.permits(isMain,selfPid,selfUid,targetUid,unpublished,(Integer)args[2],method.getName(),(String)args[1],stack)||ProviderUserReadGate.permits(isMain,selfPid,selfUid,targetUid,!unpublished,(Integer)args[2],method.getName(),(String)args[1],stack)||ProviderOnCreateReadGate.permits(isMain,selfPid,selfUid,targetUid,!unpublished,(Integer)args[2],method.getName(),(String)args[1],stack)||ProviderAndroidIdReadGate.permits(isMain,selfPid,selfUid,targetUid,!unpublished,(Integer)args[2],method.getName(),(String)args[1],stack)||ProviderEnsureSettingsReadGate.permits(isMain,selfPid,selfUid,targetUid,!unpublished,(Integer)args[2],method.getName(),(String)args[1],stack)||ProviderSsaidReadGate.permits(isMain,selfPid,selfUid,targetUid,!unpublished,(Integer)args[2],method.getName(),(String)args[1],stack);
                    if(selfRead)selfReadScope=PrimaryUserReadGate.permits(isMain,selfPid,selfUid,targetUid,!unpublished,(Integer)args[2],method.getName(),(String)args[1],stack)?"original_WatchlistLoggingHandler_getPrimaryUser_read":AllowlistUserReadGate.permits(isMain,selfPid,selfUid,targetUid,unpublished,(Integer)args[2],method.getName(),(String)args[1],stack)?"firstboot_allowlist_user_type_read":ProviderUserReadGate.permits(isMain,selfPid,selfUid,targetUid,!unpublished,(Integer)args[2],method.getName(),(String)args[1],stack)?"provider_migration_alive_user_read":"previous_original_internal_read";
                }
                if(selfRead){
                        Object internal=Class.forName("com.android.server.LocalServices").getMethod("getService",Class.class).invoke(null,Class.forName("android.app.ActivityManagerInternal"));
                        if(internal==null||!internal.getClass().getName().equals("com.android.server.am.ActivityManagerService$LocalService"))throw new IOException("Original local AMS self-process authority unavailable");
                        Field owner=internal.getClass().getDeclaredField("this$0");owner.setAccessible(true);Object ams=owner.get(internal);
                        if(ams==null||!ams.getClass().getName().equals("com.android.server.am.ActivityManagerService"))throw new IOException("Original AMS local-owner mismatch");
                        Field own=ams.getClass().getDeclaredField("MY_PID");own.setAccessible(true);if(own.getInt(null)!=pid)throw new IOException("Original AMS MY_PID mismatch");
                        int raw=(Integer)method.invoke(original,args);int observed=(Integer)ams.getClass().getMethod("checkPermission",String.class,int.class,int.class).invoke(ams,args[1],pid,uid);
                        System.err.println("KealVM_INTERNAL_USER_SELF_READ_AUTH uid="+uid+" actual_pid="+pid+" original_UID_permission_result="+raw+" original_AMS_PID_self_result="+observed+" policy=explicit_internal_read_only_self_access scope="+selfReadScope+" permission_database_grant=no public_UMS_service_unchanged=yes foreign_calls=original_UID_policy");System.err.flush();return observed;
                }
                // Retain the adapter only for explicitly recognized bootstrap read stacks.
                // Publishing PMS alone precedes original OMS read-only bootstrap.
                if(!main.isAlive()&&field.get(null)==proxy)field.set(null,original);
                return method.invoke(original,args);
            }catch(InvocationTargetException error){throw error.getCause();}
        });
        field.set(null,adapter);
        System.err.println("KealVM_INTERNAL_USER_SELF_CLIENT_INSTALLED scope=explicit_original_Settings_OMS_Rollback_Allowlist_Provider_bootstrap_self_read_stacks_only public_permission_service_unchanged=yes explicit_PID_self_policy_not_package_grant=yes");System.err.flush();
    }

    /** Diagnostic read from the registered ORIGINAL HAL, not a battery service
     * replacement or invented measurement. Host sample provenance is exported
     * separately; defaults returned by HAL do not prove a valid host reading. */
    private static void reportOriginalHealthInfo() {
        try {
            Class<?> manager=Class.forName("android.os.ServiceManager");
            IBinder endpoint=(IBinder)manager.getMethod("checkService",String.class).invoke(null,"android.hardware.health.IHealth/default");
            if(endpoint==null)throw new IOException("Original Health endpoint unavailable");
            Class<?> api=Class.forName("android.hardware.health.IHealth");
            Object health=Class.forName("android.hardware.health.IHealth$Stub").getMethod("asInterface",IBinder.class).invoke(null,endpoint);
            long before=android.os.SystemClock.elapsedRealtime();Object info=api.getMethod("getHealthInfo").invoke(health);long after=android.os.SystemClock.elapsedRealtime();StringBuilder fields=new StringBuilder();
            for(String name:new String[]{"batteryPresent","batteryLevel","batteryStatus","batteryHealth","batteryVoltageMillivolts","batteryTemperatureTenthsCelsius","batteryCurrentMicroamps","batteryCurrentAverageMicroamps","batteryChargeCounterUah","chargerAcOnline","chargerUsbOnline","chargerWirelessOnline","chargerDockOnline"})fields.append(name).append('=').append(info.getClass().getField(name).get(info)).append(';');
            System.err.println("KealVM_ORIGINAL_HEALTH_HAL_RETURN "+fields+" query_before_elapsed_ms="+before+" query_after_elapsed_ms="+after+" original_HAL=yes requested_source=host_Android_API_readonly_bridge host_snapshot_validity=compare_exported_host_battery_snapshot no_fabricated_reading=yes");System.err.flush();
        } catch(Throwable failure) {
            System.err.println("KealVM_ORIGINAL_HEALTH_HAL_READ_UNAVAILABLE no_value_fabricated=yes no_ready_claim=yes");failure.printStackTrace(System.err);System.err.flush();
        }
    }

    /** Internal metadata client only. Public original IPackageManager Binder,
     * UID-only system checks and package inventory remain unchanged. */
    static final class ProviderMetadataGate {
        static boolean permits(boolean main,boolean selfPid,boolean selfUid,boolean published,boolean originalOwner,String method,int argCount,StackTraceElement[] frames){
            if(!main||!selfPid||!selfUid||!published||!originalOwner||!"getSetupWizardPackageName".equals(method)||argCount!=0||frames==null)return false;
            boolean cache=false,provider=false,attach=false,install=false,systemProviders=false,helper=false,other=false;
            for(StackTraceElement frame:frames){String c=frame.getClassName(),m=frame.getMethodName();
                if(c.equals("com.android.providers.settings.SettingsState")&&m.equals("cacheSystemPackageNamesAndSystemSignature"))cache=true;
                if(c.equals("com.android.providers.settings.SettingsProvider")&&m.equals("onCreate"))provider=true;
                if(c.equals("android.content.ContentProvider")&&m.equals("attachInfo"))attach=true;
                if(c.equals("android.app.ActivityThread")){if(m.equals("installProvider"))install=true;if(m.equals("installSystemProviders"))systemProviders=true;}
                if(c.equals("com.android.server.am.ContentProviderHelper")&&m.equals("installSystemProviders"))helper=true;
                if(c.equals("com.android.server.SystemServer")&&m.equals("startOtherServices"))other=true;
            }
            return cache&&provider&&attach&&install&&systemProviders&&helper&&other;
        }
    }
    /** Exact same-process RoleService construction reads only. No public PMS
     * registration, inventory, permission, UID, or Computer snapshot change. */
    static final class RoleControllerReadGate {
        static boolean permits(boolean main,boolean selfPid,boolean selfUid,boolean owner,String method,int argc,StackTraceElement[] frames){
            if(!main||!selfPid||!selfUid||!owner||!"getPermissionControllerPackageName".equals(method)||argc!=0||frames==null)return false;
            return RoleStackPolicy.ordered(frames,new String[]{"android.app.ApplicationPackageManager#getPermissionControllerPackageName","android.app.role.RoleControllerManager#getRemoteServiceComponentName","android.app.role.RoleControllerManager#initializeRemoteServiceComponentName","com.android.role.RoleService#<init>","com.android.server.SystemServiceManager#startService","com.android.server.SystemServer#startOtherServices"});
        }
    }
    static final class RoleControllerServiceQueryGate {
        static boolean permits(boolean main,boolean selfPid,boolean selfUid,boolean owner,String method,String action,long flags,int user,StackTraceElement[] frames){
            if(!main||!selfPid||!selfUid||!owner||!"resolveService".equals(method)||!"android.app.role.RoleControllerService".equals(action)||flags!=0||user!=0||frames==null)return false;
            return RoleStackPolicy.ordered(frames,new String[]{"android.app.ApplicationPackageManager#resolveServiceAsUser","android.app.role.RoleControllerManager#getRemoteServiceComponentName","android.app.role.RoleControllerManager#initializeRemoteServiceComponentName","com.android.role.RoleService#<init>","com.android.server.SystemServiceManager#startService","com.android.server.SystemServer#startOtherServices"});
        }
    }
    static final class RoleStackPolicy {
    static boolean ordered(StackTraceElement[] frames,String[] required){
        int next=0;
        for(StackTraceElement frame:frames){if(frame==null)return false;String c=frame.getClassName(),m=frame.getMethodName();
            if((c.equals("android.app.ApplicationPackageManager")||c.equals("com.android.server.pm.PackageManagerService"))&&(m.startsWith("install")||m.startsWith("delete")||m.startsWith("set")||m.startsWith("grant")||m.startsWith("revoke")))return false;
            if(next<required.length&&required[next].equals(c+"#"+m))next++;
        }
        return next==required.length;
    }
    }
    private static final String ROLE_APK_SHA256="37ad5d033b59686b5a620ebcb2963fd8a9e1e40f37e231c1f6aeb6486ff327e8";
    private static Object selectedRolePackage(Object pm,Object live) throws Exception {
        Field chosen=pm.getClass().getDeclaredField("mRequiredPermissionControllerPackage"),packages=pm.getClass().getDeclaredField("mPackages");chosen.setAccessible(true);packages.setAccessible(true);
        Object selected=chosen.get(pm);if(!(selected instanceof String)||((String)selected).isEmpty())throw new IOException("Original PMS has no selected PermissionController");
        Class<?> computer=Class.forName("com.android.server.pm.Computer"),stateType=Class.forName("com.android.server.pm.pkg.PackageStateInternal");
        Object state=computer.getMethod("getPackageStateInternal",String.class).invoke(live,selected);if(state==null)throw new IOException("Original selected Role package state absent");
        Object pkg=stateType.getMethod("getPkg").invoke(state);
        if(pkg==null||((Map<?,?>)packages.get(pm)).get(selected)!=pkg)throw new IOException("Original selected Role package identity mismatch");
        Object user=state.getClass().getMethod("getUserStateOrDefault",int.class).invoke(state,0);
        if(!Boolean.TRUE.equals(user.getClass().getMethod("isInstalled").invoke(user)))throw new IOException("Original Role package not installed for user0");
        File root=new File(System.getenv("KEAL_VM_GUEST_ROOT")).getCanonicalFile();
        File source=new File((String)Class.forName("com.android.server.pm.pkg.AndroidPackage").getMethod("getBaseApkPath").invoke(pkg)).getCanonicalFile();
        if(!source.getPath().startsWith(root.getPath()+File.separator)||!source.isFile()||Files.isSymbolicLink(source.toPath())||!ROLE_APK_SHA256.equals(hash(source)))throw new IOException("Original Role APK hash/root mismatch");
        return state;
    }
    private static Object readOriginalRoleControllerLocked(Object original,Object pm,Method method,Object[] args,Thread main,int pid,int uid) throws Exception {
        Field lock=pm.getClass().getDeclaredField("mLock"),liveField=pm.getClass().getDeclaredField("mLiveComputer"),global=pm.getClass().getDeclaredField("mAppsFilter"),selected=pm.getClass().getDeclaredField("mRequiredPermissionControllerPackage");
        for(Field f:new Field[]{lock,liveField,global,selected})f.setAccessible(true);
        Field filter=Class.forName("com.android.server.pm.ComputerEngine").getDeclaredField("mAppsFilter");filter.setAccessible(true);
        synchronized(lock.get(pm)){
            Object live=liveField.get(pm),originalGlobal=global.get(pm);
            if(live==null||!live.getClass().getName().equals("com.android.server.pm.ComputerLocked")||originalGlobal==null||Proxy.isProxyClass(originalGlobal.getClass()))throw new IOException("Original Role live/global owner unavailable");
            final Object state=selectedRolePackage(pm,live),previous=filter.get(live);
            if(previous==null||(Proxy.isProxyClass(previous.getClass())&&previous!=internalRoleFilterClient))throw new IOException("Foreign live Role filter client");
            Class<?> type=Class.forName("com.android.server.pm.AppsFilterSnapshot");
            Object bounded=Proxy.newProxyInstance(type.getClassLoader(),new Class<?>[]{type},(proxy,called,values)->{
                if(called.getName().equals("toString"))return "KealVMScopedOriginalRoleRead";
                if(called.getName().equals("hashCode"))return System.identityHashCode(proxy);
                if(called.getName().equals("equals"))return proxy==values[0];
                try {
                    boolean shape=called.getName().equals("shouldFilterApplication")&&values!=null&&values.length==5&&values[0]==live&&values[1] instanceof Integer&&((Integer)values[1])==uid&&values[2]==null&&values[3]==state&&values[4] instanceof Integer&&((Integer)values[4])==0;
                    if(shape&&Thread.holdsLock(lock.get(pm))&&RoleControllerReadGate.permits(Thread.currentThread()==main,Binder.getCallingPid()==pid,Binder.getCallingUid()==uid,liveField.get(pm)==live&&global.get(pm)==originalGlobal,method.getName(),0,Thread.currentThread().getStackTrace()))return false;
                    return called.invoke(previous,values);
                }catch(InvocationTargetException e){throw e.getCause();}
            });
            Object result;
            filter.set(live,bounded);
            try {result=method.invoke(original,args);}
            finally {if(filter.get(live)!=bounded)throw new IOException("Scoped Role filter changed during original getter");filter.set(live,previous);}
            if(!(result instanceof String)||!result.equals(selected.get(pm))||global.get(pm)!=originalGlobal)throw new IOException("Original Role getter result/global mismatch");
            System.err.println("KealVM_ORIGINAL_ROLE_GETTER original_getter_invoked=yes original_PMS_lock_held=yes scoped_live_filter_restored=yes original_global_and_snapshots_unchanged=yes selected_APK_hash_verified=yes installed_user0=yes UID_override=no permission_grant=no");System.err.flush();return result;
        }
    }
    /** Separate from the pre-existing Role/WiFi policy: never broaden those
     * gates when rejecting mutation frames or foreign callbacks in this read. */
    static final class ConnectivityResourcesReadStackPolicy {
        static boolean ordered(StackTraceElement[] frames,String[] required,boolean strictInterval){
            if(frames==null||required==null||required.length==0)return false;
            int next=0;
            for(StackTraceElement frame:frames){
                if(frame==null)return false;
                String c=frame.getClassName(),m=frame.getMethodName(),key=c+"#"+m;
                boolean mutationOwner=c.equals("android.app.ApplicationPackageManager")||c.equals("android.app.ContextImpl")||
                        c.equals("android.content.Context")||c.equals("android.content.ContextWrapper")||
                        c.equals("com.android.server.pm.PackageManagerService")||c.equals("com.android.server.pm.ComputerEngine")||
                        c.equals("com.android.providers.settings.SettingsProvider")||c.equals("com.android.providers.settings.SettingsState")||
                        c.startsWith("android.provider.Settings$");
                if(mutationOwner&&(m.startsWith("insert")||m.startsWith("update")||m.startsWith("delete")||
                        m.startsWith("mutate")||m.startsWith("set")||m.startsWith("put")||m.startsWith("install")||
                        m.startsWith("grant")||m.startsWith("revoke")||m.startsWith("remove")))return false;
                if(next<required.length&&required[next].equals(key)){next++;continue;}
                if(strictInterval&&next>0&&next<required.length){
                    // Android overloads may repeat the immediately enclosing read.
                    if(required[next-1].equals(key))continue;
                    boolean constructorReflection=c.equals("java.lang.reflect.Constructor")&&
                            (m.equals("newInstance0")||m.equals("newInstance"));
                    if(constructorReflection&&required[next].equals("com.android.server.SystemServiceManager#startService"))continue;
                    return false;
                }
            }
            return next==required.length;
        }
    }
    /** Exact ConnectivityResources APEX discovery for the one original Ethernet
     * construction read. DeviceConfigUtils filters ResolveInfo.sourceDir using
     * the guest namespace prefix /apex/com.android.tethering/. The PMS in this
     * host-rooted guest process naturally returns a host-rooted path, so the
     * original result must be validated and only its real path projected back
     * into the guest namespace. */
    static final class ConnectivityResourcesQueryGate {
        static boolean permits(boolean main,boolean selfPid,boolean selfUid,boolean owner,String method,
                Object[] args,StackTraceElement[] frames){
            if(!main||!selfPid||!selfUid||!owner||!"queryIntentActivities".equals(method)||frames==null||
                    args==null||args.length!=4||!(args[0] instanceof android.content.Intent)||args[1]!=null||
                    !(args[2] instanceof Long)||!(args[3] instanceof Integer))return false;
            android.content.Intent intent=(android.content.Intent)args[0];
            boolean simpleIntent=intent.getComponent()==null&&intent.getPackage()==null&&intent.getData()==null&&
                    intent.getType()==null&&intent.getSelector()==null&&intent.getCategories()==null&&intent.getExtras()==null&&
                    intent.getFlags()==0&&intent.getClipData()==null&&intent.getIdentifier()==null&&intent.getSourceBounds()==null;
            return permitsShape(main,selfPid,selfUid,owner,method,intent.getAction(),args[1]==null,
                    (Long)args[2],(Integer)args[3],simpleIntent,frames);
        }
        static boolean permitsShape(boolean main,boolean selfPid,boolean selfUid,boolean owner,String method,
                String action,boolean resolvedTypeNull,long flags,int user,boolean simpleIntent,StackTraceElement[] frames){
            if(!main||!selfPid||!selfUid||!owner||!"queryIntentActivities".equals(method)||
                    !"com.android.server.connectivity.intent.action.SERVICE_CONNECTIVITY_RESOURCES_APK".equals(action)||
                    !resolvedTypeNull||flags!=0x100000L||user!=0||!simpleIntent||frames==null)return false;
            return ConnectivityResourcesReadStackPolicy.ordered(frames,new String[]{
                    "android.app.ApplicationPackageManager#queryIntentActivitiesAsUser",
                    "android.app.ApplicationPackageManager#queryIntentActivities",
                    "android.app.ApplicationPackageManager#queryIntentActivities",
                    "android.net.connectivity.com.android.net.module.util.DeviceConfigUtils#getConnectivityResourcesPackageName",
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
                    "com.android.server.SystemServer#startOtherServices"},true);
        }
    }

    /** A separate gate for boot120's NEXT observed Ethernet read. Do not widen
     * the already verified regex/context policies to all Dependencies methods.
     * The resolver/package/UID/backing-path validation remains the same original
     * resolver helper. Context visibility is handled only by its independent,
     * separately observed Context read gate, never by this query admission. */
    static final class ConnectivityResourcesInterfaceConfigQueryGate {
        static boolean permits(boolean main,boolean selfPid,boolean selfUid,boolean owner,String method,
                Object[] args,StackTraceElement[] frames){
            if(!main||!selfPid||!selfUid||!owner||!"queryIntentActivities".equals(method)||frames==null||
                    args==null||args.length!=4||!(args[0] instanceof android.content.Intent)||args[1]!=null||
                    !(args[2] instanceof Long)||!(args[3] instanceof Integer))return false;
            android.content.Intent intent=(android.content.Intent)args[0];
            boolean simpleIntent=intent.getComponent()==null&&intent.getPackage()==null&&intent.getData()==null&&
                    intent.getType()==null&&intent.getSelector()==null&&intent.getCategories()==null&&intent.getExtras()==null&&
                    intent.getFlags()==0&&intent.getClipData()==null&&intent.getIdentifier()==null&&intent.getSourceBounds()==null;
            return permitsShape(main,selfPid,selfUid,owner,method,intent.getAction(),args[1]==null,
                    (Long)args[2],(Integer)args[3],simpleIntent,frames);
        }
        static boolean permitsShape(boolean main,boolean selfPid,boolean selfUid,boolean owner,String method,
                String action,boolean resolvedTypeNull,long flags,int user,boolean simpleIntent,StackTraceElement[] frames){
            if(!main||!selfPid||!selfUid||!owner||!"queryIntentActivities".equals(method)||
                    !"com.android.server.connectivity.intent.action.SERVICE_CONNECTIVITY_RESOURCES_APK".equals(action)||
                    !resolvedTypeNull||flags!=0x100000L||user!=0||!simpleIntent||frames==null)return false;
            for(StackTraceElement frame:frames){
                if(frame==null)return false;String c=frame.getClassName(),m=frame.getMethodName();
                boolean metadataOwner=c.startsWith("com.android.server.pm.")||c.startsWith("com.android.providers.settings.")||
                        c.startsWith("android.content.pm.")||c.startsWith("android.app.Context")||c.startsWith("android.provider.Settings$")||
                        c.startsWith("android.net.connectivity.")||c.equals("com.android.server.ConnectivityServiceInitializer");
                if(metadataOwner&&(m.startsWith("insert")||m.startsWith("update")||m.startsWith("delete")||m.startsWith("mutate")||
                        m.startsWith("set")||m.startsWith("put")||m.startsWith("install")||m.startsWith("grant")||
                        m.startsWith("revoke")||m.startsWith("remove")))return false;
            }
            return ConnectivityResourcesReadStackPolicy.ordered(frames,new String[]{
                    "android.app.ApplicationPackageManager#queryIntentActivitiesAsUser",
                    "android.app.ApplicationPackageManager#queryIntentActivities",
                    "android.app.ApplicationPackageManager#queryIntentActivities",
                    "android.net.connectivity.com.android.net.module.util.DeviceConfigUtils#getConnectivityResourcesPackageName",
                    "android.net.connectivity.com.android.server.connectivity.ConnectivityResources#getResourcesContext",
                    "android.net.connectivity.com.android.server.connectivity.ConnectivityResources#get",
                    "android.net.connectivity.com.android.server.ethernet.EthernetTracker$Dependencies#getInterfaceConfigFromResource",
                    "android.net.connectivity.com.android.server.ethernet.EthernetTracker#<init>",
                    "android.net.connectivity.com.android.server.ethernet.EthernetTracker#<init>",
                    "android.net.connectivity.com.android.server.ethernet.EthernetService#create",
                    "com.android.server.ConnectivityServiceInitializer#createEthernetService",
                    "com.android.server.ConnectivityServiceInitializer#<init>",
                    "com.android.server.SystemServiceManager#startService",
                    "com.android.server.SystemServiceManager#startServiceFromJar",
                    "com.android.server.SystemServer#startOtherServices"},true);
        }
    }

    /** Diagnostic-only template derived from bytecode, NOT an enabled
     * visibility exception. DeviceConfigUtils returns before ContextImpl runs.
     * A match only logs/delegates the unchanged original AppsFilter result. */
    static final class ConnectivityResourcesPackageContextTrace {
        static boolean matches(boolean main,boolean selfPid,boolean selfUid,boolean sameComputer,boolean callerSettingAbsent,String method,
                int callerUid,int expectedCallerUid,int user,String targetPackage,StackTraceElement[] frames){
            if(!main||!selfPid||!selfUid||!sameComputer||!callerSettingAbsent||!"shouldFilterApplication".equals(method)||
                    expectedCallerUid<=0||callerUid!=expectedCallerUid||user!=0||
                    !"com.android.connectivity.resources".equals(targetPackage)||frames==null)return false;
            return ConnectivityResourcesReadStackPolicy.ordered(frames,new String[]{
                    "android.content.pm.PackageManager#getApplicationInfoAsUserUncached",
                    "android.app.ActivityThread#getPackageInfo",
                    "android.app.ContextImpl#createPackageContextAsUser",
                    "android.app.ContextImpl#createPackageContext",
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
                    "com.android.server.SystemServer#startOtherServices"},false);
        }
    }

    /** Only boot119's observed same-process ContextImpl read, not a package
     * allowlist. The original IPackageManager method still generates the result. */
    static final class ConnectivityResourcesApplicationInfoReadGate {
        static boolean permits(boolean main,boolean selfPid,boolean selfUid,boolean owner,String method,
                Object[] args,StackTraceElement[] frames){
            if(!main||!selfPid||!selfUid||!owner||!"getApplicationInfo".equals(method)||args==null||args.length!=3||
                    !"com.android.connectivity.resources".equals(args[0])||!(args[1] instanceof Long)||
                    ((Long)args[1])!=0x10000400L||!(args[2] instanceof Integer)||((Integer)args[2])!=0||frames==null)return false;
            for(StackTraceElement frame:frames){
                if(frame==null)return false;String c=frame.getClassName(),m=frame.getMethodName();
                boolean metadataOwner=c.startsWith("com.android.server.pm.")||c.startsWith("com.android.providers.settings.")||
                        c.startsWith("android.content.pm.")||c.startsWith("android.app.Context")||c.startsWith("android.provider.Settings$");
                if(metadataOwner&&(m.startsWith("insert")||m.startsWith("update")||m.startsWith("delete")||m.startsWith("mutate")||
                        m.startsWith("set")||m.startsWith("put")||m.startsWith("install")||m.startsWith("grant")||
                        m.startsWith("revoke")||m.startsWith("remove")))return false;
            }
            return ConnectivityResourcesReadStackPolicy.ordered(frames,new String[]{
                    "android.content.pm.PackageManager#getApplicationInfoAsUserUncached",
                    "android.content.pm.PackageManager#-$$Nest$smgetApplicationInfoAsUserUncached",
                    "android.content.pm.PackageManager$2#recompute",
                    "android.content.pm.PackageManager$2#recompute",
                    "android.app.PropertyInvalidatedCache#query",
                    "android.content.pm.PackageManager#getApplicationInfoAsUserCached",
                    "android.app.ActivityThread#getPackageInfo",
                    "android.app.ContextImpl#createPackageContextAsUser",
                    "android.app.ContextImpl#createPackageContext",
                    "android.net.connectivity.com.android.server.connectivity.ConnectivityResources#getResourcesContext",
                    "android.net.connectivity.com.android.server.connectivity.ConnectivityResources#get",
                    "android.net.connectivity.com.android.server.ethernet.EthernetTracker$Dependencies#getInterfaceRegexFromResource",
                    "android.net.connectivity.com.android.server.ethernet.EthernetTracker#<init>",
                    "android.net.connectivity.com.android.server.ethernet.EthernetTracker#<init>",
                    "android.net.connectivity.com.android.server.ethernet.EthernetService#create",
                    "com.android.server.ConnectivityServiceInitializer#createEthernetService",
                    "com.android.server.ConnectivityServiceInitializer#<init>",
                    "java.lang.reflect.Constructor#newInstance0",
                    "java.lang.reflect.Constructor#newInstance",
                    "com.android.server.SystemServiceManager#startService",
                    "com.android.server.SystemServiceManager#startServiceFromJar",
                    "com.android.server.SystemServer#startOtherServices"},true);
        }
    }
    /** Independent runtime facts, all supplied from actual objects/Binder,
     * plus the original request gate. Never infer ownership from a package name. */
    static final class ConnectivityResourcesScopedVisibilityGate {
        static boolean permits(boolean main,boolean selfPid,boolean selfUid,boolean lockHeld,boolean originalOwner,
                boolean sameComputer,boolean samePackageState,boolean callerSettingAbsent,String filterMethod,
                int callerUid,int expectedUid,int user,String readMethod,Object[] readArgs,StackTraceElement[] frames){
            if(!lockHeld||!sameComputer||!samePackageState||!callerSettingAbsent||
                    !"shouldFilterApplication".equals(filterMethod)||expectedUid<=0||callerUid!=expectedUid||user!=0)return false;
            return ConnectivityResourcesApplicationInfoReadGate.permits(main,selfPid,selfUid,originalOwner,readMethod,readArgs,frames);
        }
    }
    /** Separate boot121-observed config Context admission. This is NOT a
     * Dependencies wildcard and does not alter the verified regex gate. */
    static final class ConnectivityResourcesInterfaceConfigApplicationInfoReadGate {
        static boolean permits(boolean main,boolean selfPid,boolean selfUid,boolean owner,String method,
                Object[] args,StackTraceElement[] frames){
            if(!main||!selfPid||!selfUid||!owner||!"getApplicationInfo".equals(method)||args==null||args.length!=3||
                    !"com.android.connectivity.resources".equals(args[0])||!(args[1] instanceof Long)||
                    ((Long)args[1])!=0x10000400L||!(args[2] instanceof Integer)||((Integer)args[2])!=0||frames==null)return false;
            for(StackTraceElement frame:frames){
                if(frame==null)return false;String c=frame.getClassName(),m=frame.getMethodName();
                boolean metadataOwner=c.startsWith("com.android.server.pm.")||c.startsWith("com.android.providers.settings.")||
                        c.startsWith("android.content.pm.")||c.startsWith("android.app.Context")||c.startsWith("android.provider.Settings$")||
                        c.startsWith("android.net.connectivity.")||c.equals("com.android.server.ConnectivityServiceInitializer");
                if(metadataOwner&&(m.startsWith("insert")||m.startsWith("update")||m.startsWith("delete")||m.startsWith("mutate")||
                        m.startsWith("set")||m.startsWith("put")||m.startsWith("install")||m.startsWith("grant")||
                        m.startsWith("revoke")||m.startsWith("remove")))return false;
            }
            return ConnectivityResourcesReadStackPolicy.ordered(frames,new String[]{
                    "android.content.pm.PackageManager#getApplicationInfoAsUserUncached",
                    "android.content.pm.PackageManager#-$$Nest$smgetApplicationInfoAsUserUncached",
                    "android.content.pm.PackageManager$2#recompute",
                    "android.content.pm.PackageManager$2#recompute",
                    "android.app.PropertyInvalidatedCache#query",
                    "android.content.pm.PackageManager#getApplicationInfoAsUserCached",
                    "android.app.ActivityThread#getPackageInfo",
                    "android.app.ContextImpl#createPackageContextAsUser",
                    "android.app.ContextImpl#createPackageContext",
                    "android.net.connectivity.com.android.server.connectivity.ConnectivityResources#getResourcesContext",
                    "android.net.connectivity.com.android.server.connectivity.ConnectivityResources#get",
                    "android.net.connectivity.com.android.server.ethernet.EthernetTracker$Dependencies#getInterfaceConfigFromResource",
                    "android.net.connectivity.com.android.server.ethernet.EthernetTracker#<init>",
                    "android.net.connectivity.com.android.server.ethernet.EthernetTracker#<init>",
                    "android.net.connectivity.com.android.server.ethernet.EthernetService#create",
                    "com.android.server.ConnectivityServiceInitializer#createEthernetService",
                    "com.android.server.ConnectivityServiceInitializer#<init>",
                    "java.lang.reflect.Constructor#newInstance0",
                    "java.lang.reflect.Constructor#newInstance",
                    "com.android.server.SystemServiceManager#startService",
                    "com.android.server.SystemServiceManager#startServiceFromJar",
                    "com.android.server.SystemServer#startOtherServices"},true);
        }
    }
    static final class ConnectivityResourcesInterfaceConfigScopedVisibilityGate {
        static boolean permits(boolean main,boolean selfPid,boolean selfUid,boolean lockHeld,boolean originalOwner,
                boolean sameComputer,boolean samePackageState,boolean callerSettingAbsent,String filterMethod,
                int callerUid,int expectedUid,int user,String readMethod,Object[] readArgs,StackTraceElement[] frames){
            if(!lockHeld||!sameComputer||!samePackageState||!callerSettingAbsent||
                    !"shouldFilterApplication".equals(filterMethod)||expectedUid<=0||callerUid!=expectedUid||user!=0)return false;
            return ConnectivityResourcesInterfaceConfigApplicationInfoReadGate.permits(main,selfPid,selfUid,originalOwner,readMethod,readArgs,frames);
        }
    }

    /** Scoped filter mechanics only. A private handler type lets the existing
     * installer recognise this owned temporary client without extending its policy.
     * At most ONE exact visibility read may be adapted; all else delegates. */
    static final class ConnectivityResourcesScopedFilter implements InvocationHandler {
        final Object original;
        final java.util.function.BiPredicate<Method,Object[]> predicate;
        final java.util.concurrent.atomic.AtomicInteger admissions=new java.util.concurrent.atomic.AtomicInteger();
        ConnectivityResourcesScopedFilter(Object original,java.util.function.BiPredicate<Method,Object[]> predicate){
            if(original==null||predicate==null)throw new IllegalArgumentException("Missing original read filter");
            this.original=original;this.predicate=predicate;
        }
        public Object invoke(Object proxy,Method method,Object[] args) throws Throwable {
            if(method.getDeclaringClass()==Object.class){
                if(method.getName().equals("toString"))return "KealVMScopedOriginalConnectivityApplicationInfoRead";
                if(method.getName().equals("hashCode"))return System.identityHashCode(proxy);
                if(method.getName().equals("equals"))return args!=null&&args.length==1&&proxy==args[0];
            }
            if("shouldFilterApplication".equals(method.getName())&&predicate.test(method,args)&&admissions.compareAndSet(0,1))return false;
            try{return method.invoke(original,args);}catch(InvocationTargetException error){throw error.getCause();}
        }
    }
    /** Tested generic slot lifecycle, not a mock PMS. Never overwrite an
     * unexpected replacement during cleanup, including on an exception. */
    static final class ConnectivityResourcesScopedSlotRead {
        static Object invoke(Field slot,Object target,Object previous,Object scoped,
                java.util.concurrent.Callable<Object> read) throws Exception {
            if(slot==null||target==null||previous==null||scoped==null||read==null||slot.get(target)!=previous)
                throw new IOException("Original connectivity read filter owner changed before commit");
            slot.set(target,scoped);
            try{return read.call();}
            finally {
                if(slot.get(target)!=scoped)throw new IOException("Scoped connectivity read filter changed; foreign replacement not overwritten");
                slot.set(target,previous);
            }
        }
    }

    /** Only the observed WifiContext resource lookup may use the original
     * PMS resolver's normalised direct-boot flags. This returns its real
     * ResolveInfo objects; no package, UID or component is manufactured. */
    static final class WifiResourcesQueryGate {
        static boolean permits(boolean main,boolean selfPid,boolean selfUid,boolean owner,String method,Object[] args,StackTraceElement[] frames){
            if(!main||!selfPid||!selfUid||!owner||!"queryIntentActivities".equals(method)||args==null||args.length!=4||!(args[0] instanceof android.content.Intent)||!(args[2] instanceof Long)||!(args[3] instanceof Integer)||frames==null)return false;
            android.content.Intent intent=(android.content.Intent)args[0];
            if(!"com.android.server.wifi.intent.action.SERVICE_WIFI_RESOURCES_APK".equals(intent.getAction())||intent.getComponent()!=null||intent.getPackage()!=null||args[1]!=null||(Long)args[2]!=0x100000L||(Integer)args[3]!=0)return false;
            boolean pmCall=false,action=false,overlay=false,resourcesContext=false,resources=false,injector=false,wifiService=false,jarStart=false,systemServer=false;
            for(StackTraceElement frame:frames){String c=frame.getClassName(),m=frame.getMethodName();
                if(c.equals("android.app.ApplicationPackageManager")&&(m.equals("queryIntentActivities")||m.equals("queryIntentActivitiesAsUser")))pmCall=true;
                if(c.equals("android.net.wifi.WifiContext")&&m.equals("getApkPkgNameForAction"))action=true;
                if(c.equals("android.net.wifi.WifiContext")&&m.equals("getWifiOverlayApkPkgName"))overlay=true;
                if(c.equals("android.net.wifi.WifiContext")&&m.equals("getResourcesApkContext"))resourcesContext=true;
                if(c.equals("android.net.wifi.WifiContext")&&m.equals("getResources"))resources=true;
                if(c.equals("com.android.server.wifi.WifiInjector")&&m.equals("<init>"))injector=true;
                if(c.equals("com.android.server.wifi.WifiService")&&m.equals("<init>"))wifiService=true;
                if(c.equals("com.android.server.SystemServiceManager")&&m.equals("startServiceFromJar"))jarStart=true;
                if(c.equals("com.android.server.SystemServer")&&m.equals("startOtherServices"))systemServer=true;
            }
            return pmCall&&action&&overlay&&resourcesContext&&resources&&injector&&wifiService&&jarStart&&systemServer;
        }
    }
    /** Return only the ApplicationInfo attached to the just-verified original
     * PMS ResolveInfo for WifiContext's same-package createPackageContext call.
     * This is a path-namespace projection of the original package metadata, not
     * a fabricated UID, package, permission or application record. */
    static final class WifiResourcesApplicationInfoGate {
        static boolean permits(boolean main,boolean selfPid,boolean selfUid,boolean owner,String method,Object[] args,StackTraceElement[] frames){
            if(!main||!selfPid||!selfUid||!owner||!"getApplicationInfo".equals(method)||args==null||args.length!=3||!"com.android.wifi.resources".equals(args[0])||!(args[1] instanceof Long)||!(args[2] instanceof Integer)||((Integer)args[2])!=0||frames==null)return false;
            boolean activityPackageInfo=false,uncachedApplicationInfo=false,contextCreate=false,resourceContext=false,wifiResources=false,injector=false,wifiService=false,jarStart=false,systemServer=false;
            for(StackTraceElement frame:frames){String c=frame.getClassName(),m=frame.getMethodName();
                if(c.equals("android.app.ActivityThread")&&m.equals("getPackageInfo"))activityPackageInfo=true;
                if(c.equals("android.content.pm.PackageManager")&&m.equals("getApplicationInfoAsUserUncached"))uncachedApplicationInfo=true;
                if(c.equals("android.app.ContextImpl")&&m.equals("createPackageContextAsUser"))contextCreate=true;
                if(c.equals("android.net.wifi.WifiContext")&&m.equals("getResourcesApkContext"))resourceContext=true;
                if(c.equals("android.net.wifi.WifiContext")&&m.equals("getResources"))wifiResources=true;
                if(c.equals("com.android.server.wifi.WifiInjector")&&m.equals("<init>"))injector=true;
                if(c.equals("com.android.server.wifi.WifiService")&&m.equals("<init>"))wifiService=true;
                if(c.equals("com.android.server.SystemServiceManager")&&m.equals("startServiceFromJar"))jarStart=true;
                if(c.equals("com.android.server.SystemServer")&&m.equals("startOtherServices"))systemServer=true;
                if((c.equals("android.app.ApplicationPackageManager")||c.equals("android.app.ContextImpl"))&&(m.startsWith("install")||m.startsWith("delete")||m.startsWith("set")||m.startsWith("grant")||m.startsWith("revoke")))return false;
            }
            boolean allowed=activityPackageInfo&&uncachedApplicationInfo&&contextCreate&&resourceContext&&wifiResources&&injector&&wifiService&&jarStart&&systemServer;
            System.err.println("KealVM_WIFI_APPLICATION_INFO_GATE allowed="+allowed+" activity_thread="+activityPackageInfo+" uncached="+uncachedApplicationInfo+" context_create="+contextCreate+" resource_context="+resourceContext+" wifi_resources="+wifiResources+" injector="+injector+" service="+wifiService+" jar_start="+jarStart+" system_server="+systemServer+" arg1_type="+(args[1]==null?"null":args[1].getClass().getName())+" arg2_type="+(args[2]==null?"null":args[2].getClass().getName()));System.err.flush();
            return allowed;
        }
    }

    /** Check the original backing file before canonicalisation: checking
     * isSymbolicLink after getCanonicalFile would silently erase a symlink. */
    static final class ConnectivityResourcesSourcePath {
        static File verifiedSource(File root,String rawPath) throws IOException {
            if(root==null||rawPath==null)throw new IOException("Connectivity resources source missing");
            Path guest=root.getCanonicalFile().toPath();
            Path apex=guest.resolve("apex/com.android.tethering/priv-app");
            Path source=Paths.get(rawPath);
            if(!source.isAbsolute()||!source.equals(source.normalize())||!source.startsWith(apex)||source.equals(apex))
                throw new IOException("Connectivity resources source outside exact guest tethering APEX");
            for(Path current=source;!current.equals(guest);current=current.getParent()){
                if(current==null||Files.isSymbolicLink(current))throw new IOException("Connectivity resources source contains symlink");
            }
            File canonical=source.toFile().getCanonicalFile();
            if(!source.equals(canonical.toPath())||!Files.isRegularFile(source,LinkOption.NOFOLLOW_LINKS))
                throw new IOException("Connectivity resources source is not the original regular APK");
            return canonical;
        }
    }

    private static Object resolveOriginalConnectivityResourcesQuery(Object pm,Object[] args,File root,int uid,int pid) throws Exception {
        if(args==null||args.length!=4||!(args[0] instanceof android.content.Intent)||args[1]!=null||
                !(args[2] instanceof Long)||((Long)args[2])!=0x100000L||!(args[3] instanceof Integer)||((Integer)args[3])!=0)
            throw new IOException("Connectivity resources query shape changed");
        android.content.Intent intent=(android.content.Intent)args[0];
        Field lockField=pm.getClass().getDeclaredField("mLock");lockField.setAccessible(true);
        Object lock=lockField.get(pm);if(lock==null)throw new IOException("Original PMS lock unavailable for connectivity query");
        synchronized(lock){
            Field liveField=pm.getClass().getDeclaredField("mLiveComputer"),packagesField=pm.getClass().getDeclaredField("mPackages");
            liveField.setAccessible(true);packagesField.setAccessible(true);
            Object live=liveField.get(pm);
            if(live==null||!live.getClass().getName().equals("com.android.server.pm.ComputerLocked"))throw new IOException("Original live PMS Computer unavailable for connectivity resources read");
            String packageName="com.android.connectivity.resources";
            Class<?> computerType=Class.forName("com.android.server.pm.Computer");
            Object state=computerType.getMethod("getPackageStateInternal",String.class).invoke(live,packageName);
            if(state==null)throw new IOException("Original connectivity resources PackageState absent");
            Class<?> stateType=Class.forName("com.android.server.pm.pkg.PackageStateInternal");
            Object pkg=stateType.getMethod("getPkg").invoke(state);
            if(pkg==null||((Map<?,?>)packagesField.get(pm)).get(packageName)!=pkg)throw new IOException("Original PMS connectivity resources package identity mismatch");
            Object userState=stateType.getMethod("getUserStateOrDefault",int.class).invoke(state,0);
            if(!Boolean.TRUE.equals(userState.getClass().getMethod("isInstalled").invoke(userState)))throw new IOException("Connectivity resources APK not installed for user0");
            File source=ConnectivityResourcesSourcePath.verifiedSource(root,
                    (String)Class.forName("com.android.server.pm.pkg.AndroidPackage").getMethod("getBaseApkPath").invoke(pkg));
            Method query=Class.forName("com.android.server.pm.resolution.ComponentResolverApi").getDeclaredMethod("queryActivities",computerType,android.content.Intent.class,String.class,long.class,int.class);
            query.setAccessible(true);
            Class<?> engine=Class.forName("com.android.server.pm.ComputerEngine");
            Field resolverField=engine.getDeclaredField("mComponentResolver");resolverField.setAccessible(true);
            @SuppressWarnings("unchecked") List<Object> matches=(List<Object>)query.invoke(resolverField.get(live),live,intent,null,0x1c0000L,0);
            if(matches==null||matches.size()!=1)throw new IOException("Original connectivity resources resolver expected exactly one real component; got "+(matches==null?-1:matches.size()));
            android.content.pm.ResolveInfo info=(android.content.pm.ResolveInfo)matches.get(0);
            android.content.pm.ActivityInfo activity=info.activityInfo;
            int expectedAppId=(Integer)Class.forName("com.android.server.pm.pkg.PackageState").getMethod("getAppId").invoke(state);
            if(activity==null||!packageName.equals(activity.packageName)||!"android.app.Activity".equals(activity.name)||!activity.exported||activity.applicationInfo==null||
                    !packageName.equals(activity.applicationInfo.packageName)||!activity.enabled||!activity.applicationInfo.enabled||
                    (activity.applicationInfo.flags&1)==0||expectedAppId<=0||expectedAppId>=100000||activity.applicationInfo.uid!=expectedAppId)
                throw new IOException("Original connectivity resources Activity/PMS uid mismatch");
            File resolvedSource=new File(activity.applicationInfo.sourceDir).getCanonicalFile();
            if(!resolvedSource.equals(source))throw new IOException("Original connectivity resources resolver source differs from installed PackageState");
            if(activity.applicationInfo.publicSourceDir!=null&&!new File(activity.applicationInfo.publicSourceDir).getCanonicalFile().equals(source))
                throw new IOException("Original connectivity resources publicSource differs from installed APK");
            String guestSource="/"+root.toPath().relativize(source.toPath()).toString().replace(File.separatorChar,'/');
            if(!guestSource.startsWith("/apex/com.android.tethering/priv-app/"))throw new IOException("Connectivity resource source lacks canonical guest APEX path");
            // Pinned Android 35: ActivityIntentResolver.newResult allocates ResolveInfo;
            // PackageInfoUtils.generateActivityInfo allocates ActivityInfo and calls
            // generateApplicationInfo -> AndroidPackageUtils.generateAppInfoWithoutState
            // -> PackageImpl.toAppInfoWithoutStateWithoutFlags (new ApplicationInfo).
            // Thus this is the resolver's fresh return metadata, not a PackageState
            // field/cache. Only these source paths are projected; no new package,
            // ResolveInfo, UID, flags or user state is manufactured.
            activity.applicationInfo.sourceDir=guestSource;
            if(activity.applicationInfo.publicSourceDir!=null)activity.applicationInfo.publicSourceDir=guestSource;
            if(!source.equals(new File((String)Class.forName("com.android.server.pm.pkg.AndroidPackage").getMethod("getBaseApkPath").invoke(pkg)).getCanonicalFile())||
                    expectedAppId!=((Integer)Class.forName("com.android.server.pm.pkg.PackageState").getMethod("getAppId").invoke(state)))
                throw new IOException("Original connectivity PMS source/appId changed during read");
            Object slice=Class.forName("android.content.pm.ParceledListSlice").getConstructor(List.class).newInstance(matches);
            System.err.println("KealVM_CONNECTIVITY_RESOURCES_QUERY IPackageManager_request=exact_read_only original_PMS_resolver_invoked=yes original_PMS_package_identity=yes installed_user0=yes original_resolver_flags=0x1c0000 original_ResolveInfo_count=1 source_under_guest_tethering_apex=yes original_PMS_lock_held=yes fresh_resolver_metadata_by_pinned_bytecode=yes guest_namespace_source_projection=yes original_host_source="+source.getPath()+" guest_source="+guestSource+" package="+packageName+" activity=android.app.Activity original_package_appId="+expectedAppId+" original_result_uid="+activity.applicationInfo.uid+" actual_uid="+uid+" pid="+pid+" permission_grant=no UID_override=no package_inventory_mutated=no");System.err.flush();
            return slice;
        }
    }

    private static final String CONNECTIVITY_RESOURCES_APK_SHA256="2f6089d53c0d419e3127ac65ddb0eb58875481ca82f68b09c628966112dcf8bf";
    /** Calls the ORIGINAL public getter with its ORIGINAL arguments and real
     * Binder identity. Holding mLock makes original snapshotComputer(true)
     * select mLiveComputer (verified in the pinned Android 35 bytecode). Only
     * its local filter slot is borrowed; global/sSnapshot are never written.
     * No ApplicationInfo allocation, cache invalidation or source/UID rewrite. */
    private static Object readOriginalConnectivityApplicationInfoLocked(Object original,Object pm,Method method,Object[] args,
            Thread main,int pid,int uid,File root) throws Exception {
        final StackTraceElement[] observedFrames=Thread.currentThread().getStackTrace();
        final boolean regexRead=ConnectivityResourcesApplicationInfoReadGate.permits(Thread.currentThread()==main,
                Binder.getCallingPid()==pid,Binder.getCallingUid()==uid,true,method.getName(),args,observedFrames);
        final boolean configRead=ConnectivityResourcesInterfaceConfigApplicationInfoReadGate.permits(Thread.currentThread()==main,
                Binder.getCallingPid()==pid,Binder.getCallingUid()==uid,true,method.getName(),args,observedFrames);
        if(regexRead==configRead)throw new IOException("Connectivity ApplicationInfo request missing or ambiguous observed read site");
        requirePrivateBinderTransport("connectivity_original_application_info_read");
        final Method lookup=Class.forName("android.os.ServiceManager").getDeclaredMethod("checkService",String.class);
        final Field serviceOwner=Class.forName("com.android.server.pm.IPackageManagerBase").getDeclaredField("mService");serviceOwner.setAccessible(true);
        if(lookup.invoke(null,"package")!=original||serviceOwner.get(original)!=pm)throw new IOException("Original Connectivity PMS owner changed");
        Field lockField=pm.getClass().getDeclaredField("mLock"),liveField=pm.getClass().getDeclaredField("mLiveComputer"),
                globalField=pm.getClass().getDeclaredField("mAppsFilter"),packagesField=pm.getClass().getDeclaredField("mPackages"),
                snapshotField=pm.getClass().getDeclaredField("sSnapshot");
        for(Field f:new Field[]{lockField,liveField,globalField,packagesField,snapshotField})f.setAccessible(true);
        Object lock=lockField.get(pm);if(lock==null)throw new IOException("Original PMS lock absent");
        synchronized(lock){
            final Object live=liveField.get(pm),global=globalField.get(pm);
            if(live==null||!live.getClass().getName().equals("com.android.server.pm.ComputerLocked")||global==null||
                    Proxy.isProxyClass(global.getClass()))throw new IOException("Original connectivity live/global filter unavailable");
            Object selected=pm.getClass().getMethod("snapshotComputer").invoke(pm);
            if(selected!=live)throw new IOException("Locked original PMS getter did not select the live Computer");
            Object snapshot=((java.util.concurrent.atomic.AtomicReference<?>)snapshotField.get(null)).get();
            Class<?> computer=Class.forName("com.android.server.pm.Computer"),stateType=Class.forName("com.android.server.pm.pkg.PackageStateInternal"),
                    packageType=Class.forName("com.android.server.pm.pkg.AndroidPackage");
            final Object state=computer.getMethod("getPackageStateInternal",String.class).invoke(live,"com.android.connectivity.resources");
            if(state==null)throw new IOException("Original Connectivity PackageState missing");
            Object pkg=stateType.getMethod("getPkg").invoke(state);
            if(pkg==null||((Map<?,?>)packagesField.get(pm)).get("com.android.connectivity.resources")!=pkg)
                throw new IOException("Original Connectivity parsed package identity mismatch");
            Object userState=stateType.getMethod("getUserStateOrDefault",int.class).invoke(state,0);
            if(!Boolean.TRUE.equals(userState.getClass().getMethod("isInstalled").invoke(userState)))
                throw new IOException("Connectivity resources not installed for real user0");
            File source=ConnectivityResourcesSourcePath.verifiedSource(root,(String)packageType.getMethod("getBaseApkPath").invoke(pkg));
            if(!CONNECTIVITY_RESOURCES_APK_SHA256.equals(hash(source)))throw new IOException("Pinned original Connectivity resources APK hash mismatch");
            int appId=(Integer)Class.forName("com.android.server.pm.pkg.PackageState").getMethod("getAppId").invoke(state);
            if(appId<=0||appId>=100000||appId==uid)throw new IOException("Original Connectivity user0 appId invalid or equals caller");
            Field slot=Class.forName("com.android.server.pm.ComputerEngine").getDeclaredField("mAppsFilter");slot.setAccessible(true);
            Object previous=slot.get(live);
            if(previous==null||(Proxy.isProxyClass(previous.getClass())&&previous!=internalRoleFilterClient))
                throw new IOException("Foreign connectivity live filter; original getter not adapted");
            // Baseline uses the original getter, flags and original visibility.
            // A successful original result never needs a visibility exception.
            Object baseline=method.invoke(original,args);
            Object result=baseline;int admitted=0;
            if(baseline==null){
                final Object[] readArgs=args.clone();
                final java.util.concurrent.atomic.AtomicReference<Object> boundedRef=new java.util.concurrent.atomic.AtomicReference<>();
                ConnectivityResourcesScopedFilter handler=new ConnectivityResourcesScopedFilter(previous,(called,values)->{
                    if(values==null||values.length!=5||!(values[1] instanceof Integer)||!(values[4] instanceof Integer))return false;
                    try {
                        boolean owner=lookup.invoke(null,"package")==original&&serviceOwner.get(original)==pm&&liveField.get(pm)==live&&
                                globalField.get(pm)==global&&slot.get(live)==boundedRef.get();
                        if(configRead)return ConnectivityResourcesInterfaceConfigScopedVisibilityGate.permits(Thread.currentThread()==main,Binder.getCallingPid()==pid,
                                Binder.getCallingUid()==uid,Thread.holdsLock(lock),owner,values[0]==live,values[3]==state,values[2]==null,
                                called.getName(),(Integer)values[1],uid,(Integer)values[4],method.getName(),readArgs,Thread.currentThread().getStackTrace());
                        return ConnectivityResourcesScopedVisibilityGate.permits(Thread.currentThread()==main,Binder.getCallingPid()==pid,
                                Binder.getCallingUid()==uid,Thread.holdsLock(lock),owner,values[0]==live,values[3]==state,values[2]==null,
                                called.getName(),(Integer)values[1],uid,(Integer)values[4],method.getName(),readArgs,Thread.currentThread().getStackTrace());
                    }catch(ReflectiveOperationException failure){throw new IllegalStateException("Connectivity original getter owner check failed",failure);}
                });
                Class<?> filterType=Class.forName("com.android.server.pm.AppsFilterSnapshot");
                Object bounded=Proxy.newProxyInstance(filterType.getClassLoader(),new Class<?>[]{filterType},handler);boundedRef.set(bounded);
                result=ConnectivityResourcesScopedSlotRead.invoke(slot,live,previous,bounded,()->method.invoke(original,args));
                admitted=handler.admissions.get();
            }
            if(slot.get(live)!=previous||liveField.get(pm)!=live||globalField.get(pm)!=global||
                    ((java.util.concurrent.atomic.AtomicReference<?>)snapshotField.get(null)).get()!=snapshot||
                    ((Map<?,?>)packagesField.get(pm)).get("com.android.connectivity.resources")!=pkg||
                    !source.equals(new File((String)packageType.getMethod("getBaseApkPath").invoke(pkg)).getCanonicalFile())||
                    appId!=(Integer)Class.forName("com.android.server.pm.pkg.PackageState").getMethod("getAppId").invoke(state))
                throw new IOException("Connectivity original PMS state/filter changed during read");
            if(result!=null){
                if(!(result instanceof android.content.pm.ApplicationInfo))throw new IOException("Original Connectivity getter returned unexpected type");
                android.content.pm.ApplicationInfo info=(android.content.pm.ApplicationInfo)result;
                if(!"com.android.connectivity.resources".equals(info.packageName)||info.uid!=appId||!info.enabled||
                        (info.flags&1)==0||info.sourceDir==null||!source.equals(new File(info.sourceDir).getCanonicalFile())||
                        (info.publicSourceDir!=null&&!source.equals(new File(info.publicSourceDir).getCanonicalFile())))
                    throw new IOException("Original Connectivity ApplicationInfo source/package/UID mismatch");
            }
            System.err.println("KealVM_CONNECTIVITY_ORIGINAL_APPLICATION_INFO original_IPackageManager_getter_invoked=yes original_flags=0x10000400 user=0 read_site="+(configRead?"ethernet_interface_config":"ethernet_interface_regex")+" original_baseline="+(baseline==null?"null":"non_null")+" scoped_visibility_reads="+admitted+" original_result="+(result==null?"null":"ApplicationInfo")+" original_PMS_package_identity=yes original_APK_hash_verified=yes original_package_appId="+appId+" caller_uid="+uid+" snapshot_selected_original_live=yes original_live_filter_restored=yes global_filter_and_snapshots_unchanged=yes ApplicationInfo_fields_rewritten=no ApplicationInfo_manufactured=no cached_result_injected=no UID_override=no permission_grant=no");System.err.flush();
            return result;
        }
    }

    private static Object resolveOriginalWifiResourcesQuery(Object pm,Object[] args,File root,int uid,int pid) throws Exception {
        if(args==null||args.length!=4||!(args[0] instanceof android.content.Intent))throw new IOException("WiFi resources query shape changed");
        android.content.Intent intent=(android.content.Intent)args[0];
        Field liveField=pm.getClass().getDeclaredField("mLiveComputer"),packagesField=pm.getClass().getDeclaredField("mPackages");liveField.setAccessible(true);packagesField.setAccessible(true);
        Object live=liveField.get(pm);if(live==null||!live.getClass().getName().equals("com.android.server.pm.ComputerLocked"))throw new IOException("Original live PMS Computer unavailable for WiFi resource read");
        Class<?> computerType=Class.forName("com.android.server.pm.Computer");
        Object state=computerType.getMethod("getPackageStateInternal",String.class).invoke(live,"com.android.wifi.resources");
        if(state==null)throw new IOException("Original WiFi resource PackageState absent");
        Class<?> stateType=Class.forName("com.android.server.pm.pkg.PackageStateInternal");Object pkg=stateType.getMethod("getPkg").invoke(state);
        if(pkg==null||((Map<?,?>)packagesField.get(pm)).get("com.android.wifi.resources")!=pkg)throw new IOException("Original PMS WiFi resource package identity mismatch");
        Object userState=state.getClass().getMethod("getUserStateOrDefault",int.class).invoke(state,0);
        if(!Boolean.TRUE.equals(userState.getClass().getMethod("isInstalled").invoke(userState)))throw new IOException("Original WiFi resources APK is not installed for user0");
        String base=(String)Class.forName("com.android.server.pm.pkg.AndroidPackage").getMethod("getBaseApkPath").invoke(pkg);
        File source=new File(base).getCanonicalFile(),expectedApex=new File(root,"apex/com.android.wifi/priv-app").getCanonicalFile();
        if(!source.getPath().startsWith(expectedApex.getPath()+File.separator)||!source.isFile()||Files.isSymbolicLink(source.toPath()))throw new IOException("WiFi resources source is not the guest's original WiFi APEX APK");
        Class<?> engine=Class.forName("com.android.server.pm.ComputerEngine");Field resolverField=engine.getDeclaredField("mComponentResolver");resolverField.setAccessible(true);Object resolver=resolverField.get(live);
        Method query=Class.forName("com.android.server.pm.resolution.ComponentResolverApi").getDeclaredMethod("queryActivities",computerType,android.content.Intent.class,String.class,long.class,int.class);query.setAccessible(true);
        @SuppressWarnings("unchecked") List<Object> matches=(List<Object>)query.invoke(resolver,live,intent,null,0x1c0000L,0);
        if(matches==null||matches.size()!=1)throw new IOException("Original normalised WiFi resource resolver expected exactly one real candidate; got "+(matches==null?-1:matches.size()));
        Object resolve=matches.get(0);android.content.pm.ResolveInfo info=(android.content.pm.ResolveInfo)resolve;android.content.pm.ActivityInfo activity=info.activityInfo;
        if(activity==null||!"com.android.wifi.resources".equals(activity.packageName)||!"android.app.Activity".equals(activity.name)||!activity.exported||activity.applicationInfo==null||(activity.applicationInfo.flags&1)==0||activity.applicationInfo.uid==uid)throw new IOException("Original WiFi resolver component/system package attributes mismatch");
        File resolvedSource=new File(activity.applicationInfo.sourceDir).getCanonicalFile();if(!resolvedSource.equals(source))throw new IOException("Original resolver WiFi source differs from installed PackageState");
        String guestSource="/"+root.toPath().relativize(source.toPath()).toString().replace(File.separatorChar,'/');
        if(!guestSource.startsWith("/apex/com.android.wifi/priv-app/"))throw new IOException("Original WiFi source has no canonical guest APEX path");
        // This original resolver result is a fresh metadata object. Project only
        // its real on-disk source into the guest namespace: WiFi's own verifier
        // requires /apex/com.android.wifi, while PMS stores host-rooted paths.
        // The namespace maps back to the same verified file; no APK or UID is invented.
        activity.applicationInfo.sourceDir=guestSource;
        if(activity.applicationInfo.publicSourceDir!=null)activity.applicationInfo.publicSourceDir=guestSource;
        wifiResourcesApplicationInfo=activity.applicationInfo;
        // PMS may have cached an earlier visibility-filtered null ApplicationInfo.
        // Invalidate only PackageManager's framework ApplicationInfo query cache,
        // after verifying the real WiFi package and exact constructor read. This
        // changes no package, permission, UID or other service registry state.
        Class<?> packageManagerClass=Class.forName("android.content.pm.PackageManager");Field appInfoCache=packageManagerClass.getDeclaredField("sApplicationInfoCache");appInfoCache.setAccessible(true);Object cache=appInfoCache.get(null);
        if(cache==null)throw new IOException("PackageManager ApplicationInfo cache unavailable for exact WiFi read");
        cache.getClass().getMethod("invalidateCache").invoke(cache);
        Object slice=Class.forName("android.content.pm.ParceledListSlice").getConstructor(List.class).newInstance(matches);
        System.err.println("KealVM_WIFI_RESOURCES_QUERY original_IPackageManager_query=exact_read_only=yes original_PMS_package_identity=yes installed_user0=yes original_resolver_flags=0x1c0000 original_ResolveInfo_count=1 original_APEX_source_verified=yes guest_namespace_source_projection=yes filtered_null_application_info_cache_invalidated=yes original_host_source="+source.getPath()+" guest_source="+guestSource+" package=com.android.wifi.resources activity=android.app.Activity actual_uid="+uid+" pid="+pid+" permission_grant=no UID_override=no package_inventory_mutated=no");System.err.flush();
        return slice;
    }

    private static Object resolveOriginalRoleControllerService(Object original,Object pm,Method requested,Object[] args,Thread main,int pid,int uid) throws Exception {
        if(args==null||args.length!=4||!(args[0] instanceof android.content.Intent)||args[1]!=null||!(args[2] instanceof Long)||!(args[3] instanceof Integer))throw new IOException("Original Role service query shape changed");
        android.content.Intent intent=(android.content.Intent)args[0];
        if(!"android.app.role.RoleControllerService".equals(intent.getAction())||intent.getComponent()!=null||intent.getPackage()==null||((Long)args[2])!=0||((Integer)args[3])!=0)throw new IOException("Original Role query scope changed");
        Field lock=pm.getClass().getDeclaredField("mLock"),liveField=pm.getClass().getDeclaredField("mLiveComputer"),selected=pm.getClass().getDeclaredField("mRequiredPermissionControllerPackage"),global=pm.getClass().getDeclaredField("mAppsFilter");
        Field filter=Class.forName("com.android.server.pm.ComputerEngine").getDeclaredField("mAppsFilter");
        for(Field f:new Field[]{lock,liveField,selected,global,filter})f.setAccessible(true);
        synchronized(lock.get(pm)){
            Object live=liveField.get(pm),originalGlobal=global.get(pm);
            if(live==null||!live.getClass().getName().equals("com.android.server.pm.ComputerLocked")||originalGlobal==null||Proxy.isProxyClass(originalGlobal.getClass()))throw new IOException("Original Role live/global owner missing");
            final Object state=selectedRolePackage(pm,live),previous=filter.get(live);
            if(previous==null||(Proxy.isProxyClass(previous.getClass())&&previous!=internalRoleFilterClient)||!intent.getPackage().equals(selected.get(pm)))throw new IOException("Foreign Role live filter or nonselected package");
            Class<?> type=Class.forName("com.android.server.pm.AppsFilterSnapshot");
            Object bounded=Proxy.newProxyInstance(type.getClassLoader(),new Class<?>[]{type},(proxy,called,values)->{
                if(called.getName().equals("toString"))return "KealVMScopedOriginalRoleServiceRead";
                if(called.getName().equals("hashCode"))return System.identityHashCode(proxy);
                if(called.getName().equals("equals"))return proxy==values[0];
                try {
                    boolean shape=called.getName().equals("shouldFilterApplication")&&values!=null&&values.length==5&&values[0]==live&&values[1] instanceof Integer&&((Integer)values[1])==uid&&values[2]==null&&values[3]==state&&values[4] instanceof Integer&&((Integer)values[4])==0;
                    if(shape&&Thread.holdsLock(lock.get(pm))&&RoleControllerServiceQueryGate.permits(Thread.currentThread()==main,Binder.getCallingPid()==pid,Binder.getCallingUid()==uid,liveField.get(pm)==live&&global.get(pm)==originalGlobal,requested.getName(),intent.getAction(),(Long)args[2],(Integer)args[3],Thread.currentThread().getStackTrace()))return false;
                    return called.invoke(previous,values);
                }catch(InvocationTargetException e){throw e.getCause();}
            });
            Object result;filter.set(live,bounded);
            // Preserve ORIGINAL PMS flag/direct-boot/user-state normalization,
            // permission checks and resolver selection, not a raw zero-flag
            // ComponentResolver shortcut that returned no real service.
            try {result=requested.invoke(original,args);}
            finally {if(filter.get(live)!=bounded)throw new IOException("Scoped Role service filter changed");filter.set(live,previous);}
            if(!(result instanceof android.content.pm.ResolveInfo))throw new IOException("Original PMS Role resolver returned no selected service");
            android.content.pm.ResolveInfo match=(android.content.pm.ResolveInfo)result;android.content.pm.ServiceInfo si=match.serviceInfo;
            if(si==null||!intent.getPackage().equals(si.packageName)||si.applicationInfo==null||!si.exported||!"com.android.role.controller.service.RoleControllerServiceImpl".equals(si.name)||si.permission!=null)throw new IOException("Original Role service differs from pinned APK manifest");
            File root=new File(System.getenv("KEAL_VM_GUEST_ROOT")).getCanonicalFile(),source=new File(si.applicationInfo.sourceDir).getCanonicalFile();
            if(!source.getPath().startsWith(root.getPath()+File.separator)||!source.isFile()||Files.isSymbolicLink(source.toPath())||!ROLE_APK_SHA256.equals(hash(source))||global.get(pm)!=originalGlobal)throw new IOException("Original Role resolver APK/global owner mismatch");
            System.err.println("KealVM_ORIGINAL_ROLE_SERVICE_QUERY source=original_PMS_resolveService original_ResolveInfo=yes original_flag_normalization_preserved=yes original_PMS_lock_held=yes scoped_live_filter_restored=yes selected_APK_and_manifest_verified=yes installed_user0=yes package_inventory_unchanged=yes permission_grant=no UID_override=no desktop_claim=no");System.err.flush();return match;
        }
    }
    /** A process-local client for the original AlarmManager's one immutable
     * DATE_CHANGED sender. Android's system context attributes it to "android"
     * while this process has a host App UID. Use ORIGINAL AMS's explicit creator
     * API with the UID read from ORIGINAL PMS, not a fake getuid/Binder identity,
     * fabricated package, replaced public service or swallowed denial.
     *
     * This is cooperative single-host-UID compatibility, not a hostile-code
     * security boundary. No arbitrary client may choose a creator here.
     */
    static final class AlarmDateChangeGate {
        static boolean permits(boolean main,boolean selfPid,boolean selfUid,boolean owner,
                String method,int type,String pkg,boolean attributionNull,boolean tokenNull,
                boolean whoNull,int request,int intentCount,String action,int intentFlags,
                boolean plain,boolean typesNull,int flags,boolean optionsNull,int user,
                StackTraceElement[] frames){
            if(!main||!selfPid||!selfUid||!owner||!"getIntentSenderWithFeature".equals(method)||
               type!=1||!"android".equals(pkg)||!attributionNull||!tokenNull||!whoNull||
               request!=0||intentCount!=1||!"android.intent.action.DATE_CHANGED".equals(action)||
               intentFlags!=0x20200000||!plain||!typesNull||flags!=0x04000000||!optionsNull||user!=-1||frames==null)return false;
            String[] required={"android.app.PendingIntent#getBroadcastAsUser",
                "com.android.server.alarm.AlarmManagerService#onStart",
                "com.android.server.SystemServiceManager#startService",
                "com.android.server.SystemServer#startOtherServices",
                "com.android.server.SystemServer#run","com.android.server.SystemServer#main",
                "keal.vm.guest.KealBootstrap#main"};
            int next=0;
            for(StackTraceElement f:frames){
                if(f==null)return false;
                if(f.getClassName().equals("android.os.Binder")&&f.getMethodName().equals("execTransact"))return false;
                if(next<required.length&&required[next].equals(f.getClassName()+"#"+f.getMethodName()))next++;
            }
            return next==required.length;
        }
    }
    private static void installAlarmDateChangeClient(final Object ams,final Thread main) throws Exception {
        final int pid=android.os.Process.myPid(),uid=android.os.Process.myUid();
        final Class<?> activity=Class.forName("android.app.ActivityManager"),api=Class.forName("android.app.IActivityManager");
        Field singletonField=activity.getDeclaredField("IActivityManagerSingleton");singletonField.setAccessible(true);
        final Object singleton=singletonField.get(null);
        final Field instance=Class.forName("android.util.Singleton").getDeclaredField("mInstance");instance.setAccessible(true);
        final Method lookup=Class.forName("android.os.ServiceManager").getDeclaredMethod("checkService",String.class);
        final Method creator=ams.getClass().getMethod("getIntentSenderWithFeatureAsApp",int.class,String.class,String.class,
                IBinder.class,String.class,int.class,android.content.Intent[].class,String[].class,int.class,android.os.Bundle.class,int.class,int.class);
        synchronized(singleton){
            Object original=activity.getDeclaredMethod("getService").invoke(null);
            if(original!=ams||lookup.invoke(null,"activity")!=ams||!api.isInstance(ams))throw new IOException("Original AMS client/registered owner mismatch");
            Object adapter=Proxy.newProxyInstance(api.getClassLoader(),new Class<?>[]{api},(proxy,method,args)->{
                if(method.getName().equals("toString"))return "KealVMOriginalAlarmDateChangeClient";
                if(method.getName().equals("hashCode"))return System.identityHashCode(proxy);
                if(method.getName().equals("equals"))return proxy==args[0];
                try{
                    if(args!=null&&args.length==11&&method.getName().equals("getIntentSenderWithFeature")){
                        android.content.Intent[] intents=(android.content.Intent[])args[6];
                        android.content.Intent intent=intents!=null&&intents.length==1?intents[0]:null;
                        boolean plain=intent!=null&&intent.getComponent()==null&&intent.getPackage()==null&&
                            intent.getData()==null&&intent.getType()==null&&intent.getCategories()==null&&
                            intent.getSelector()==null&&intent.getClipData()==null&&intent.getExtras()==null&&!intent.hasFileDescriptors();
                        boolean owner=instance.get(singleton)==proxy&&lookup.invoke(null,"activity")==ams;
                        if(AlarmDateChangeGate.permits(Thread.currentThread()==main,Binder.getCallingPid()==pid,Binder.getCallingUid()==uid,owner,
                                method.getName(),(Integer)args[0],(String)args[1],args[2]==null,args[3]==null,args[4]==null,(Integer)args[5],
                                intents==null?0:intents.length,intent==null?null:intent.getAction(),intent==null?0:intent.getFlags(),plain,
                                args[7]==null,(Integer)args[8],args[9]==null,(Integer)args[10],Thread.currentThread().getStackTrace())){
                            requirePrivateBinderTransport("alarm_date_change_creator");
                            Class<?> key=Class.forName("android.content.pm.PackageManagerInternal");
                            Method get=Class.forName("com.android.server.LocalServices").getMethod("getService",Class.class);
                            Object pm=get.invoke(null,key);
                            if(pm==null||!pm.getClass().getName().equals("com.android.server.pm.PackageManagerService$PackageManagerInternalImpl"))throw new IOException("Original PMS unavailable");
                            Object snapshot=key.getMethod("snapshot").invoke(pm);Class<?> computer=Class.forName("com.android.server.pm.Computer");
                            int core=(Integer)computer.getMethod("getPackageUid",String.class,long.class,int.class).invoke(snapshot,"android",0x10000000L,0);
                            Object state=computer.getMethod("getPackageStateInternal",String.class).invoke(snapshot,"android");
                            Class<?> stateType=Class.forName("com.android.server.pm.pkg.PackageState");
                            Object userState=state==null?null:stateType.getMethod("getUserStateOrDefault",int.class).invoke(state,0);
                            if(core!=1000||state==null||!"android".equals(stateType.getMethod("getPackageName").invoke(state))||
                               ((Integer)stateType.getMethod("getAppId").invoke(state))!=core||
                               !(Boolean)userState.getClass().getMethod("isInstalled").invoke(userState)||get.invoke(null,key)!=pm)
                                throw new IOException("Original installed core creator cannot be verified");
                            // Retain proof that the public API still DENIES the real
                            // host UID. Do not modify PMS or make isSameApp true.
                            try{method.invoke(ams,args);throw new IOException("Original AMS denial no longer matches profile");}
                            catch(InvocationTargetException denied){if(!AlarmPackageFailure.deniedForCaller(denied.getCause(),pid,uid))throw denied;}
                            Object[] explicit=Arrays.copyOf(args,12);explicit[11]=core;
                            Object result=creator.invoke(ams,explicit);
                            if(result==null||!result.getClass().getName().equals("com.android.server.am.PendingIntentRecord"))throw new IOException("Original AMS did not create a PendingIntentRecord");
                            System.err.println("KealVM_ALARM_DATE_CREATOR original_public_actual_UID=denied explicit_original_AMS_creator="+core+" source=original_installed_PMS_android actual_kernel_UID="+uid+" action=DATE_CHANGED original_PendingIntentRecord=yes registered_AMS_unchanged=yes all_nonmatching_calls_delegate=yes host_permission_grant=no wakeup_capability=no desktop_verified=no");System.err.flush();return result;
                        }
                    }
                    return method.invoke(ams,args);
                }catch(InvocationTargetException error){throw error.getCause();}
            });
            if(instance.get(singleton)!=ams||lookup.invoke(null,"activity")!=ams)throw new IOException("Original AMS changed before client commit");
            instance.set(singleton,adapter);
            System.err.println("KealVM_ALARM_DATE_CLIENT_INSTALLED scope=process_local_exact_original_onStart_DATE_CHANGED explicit_creator_API=yes public_Binder_unchanged=yes kernel_UID_unchanged=yes desktop_verified=no");System.err.flush();
        }
    }
    /** Failure-only diagnostics. The private Android 15 PackageManagerInternal is
     * an abstract class, not a java.lang.reflect.Proxy interface. Never replace
     * it or change the outcome of PendingIntent authorization. */
    static final class AlarmPackageFailure {
        private static final String[] CALLS={
            "com.android.server.am.ActivityManagerService#getIntentSenderWithFeatureAsApp",
            "com.android.server.am.ActivityManagerService#getIntentSenderWithFeature",
            "android.app.PendingIntent#getBroadcastAsUser",
            "com.android.server.alarm.AlarmManagerService#onStart"};
        static boolean matches(Throwable failure,int pid,int uid){
            if(pid<=0||uid<=0)return false;
            String message="Permission Denial: getIntentSender() from pid="+pid+", uid="+uid+" is not allowed to send as package android";
            for(int depth=0;failure!=null&&depth<8;depth++,failure=failure.getCause()){
                if(!(failure instanceof SecurityException)||!message.equals(failure.getMessage()))continue;
                StackTraceElement[] trace=failure.getStackTrace();
                if(trace==null||trace.length<CALLS.length)return false;
                for(int i=0;i<CALLS.length;i++){
                    StackTraceElement f=trace[i];
                    if(f==null||!CALLS[i].equals(f.getClassName()+"#"+f.getMethodName()))return false;
                }
                return true;
            }
            return false;
        }
        /** The same denial observed through a reflective re-invocation of the
         * original method. Reflection inserts Method.invoke frames, so stack
         * adjacency cannot hold; require the exact message plus the two original
         * AMS frames instead. Used only to prove the public API still denies the
         * real UID before the explicit creator is used. */
        static boolean deniedForCaller(Throwable failure,int pid,int uid){
            if(pid<=0||uid<=0)return false;
            String message="Permission Denial: getIntentSender() from pid="+pid+", uid="+uid+" is not allowed to send as package android";
            for(int depth=0;failure!=null&&depth<8;depth++,failure=failure.getCause()){
                if(!(failure instanceof SecurityException)||!message.equals(failure.getMessage()))continue;
                StackTraceElement[] trace=failure.getStackTrace();
                if(trace==null||trace.length<2)return false;
                for(int i=0;i<2;i++){
                    StackTraceElement f=trace[i];
                    if(f==null||!CALLS[i].equals(f.getClassName()+"#"+f.getMethodName()))return false;
                }
                return true;
            }
            return false;
        }
        // Package appIds are guest metadata, not Linux credentials. The caller
        // must round-trip in this user, and the installed state must agree with
        // the visible UID. A lookup miss is not an identity conflict.
        static boolean conflict(int uid,int callerAppId,int callerInUser,int resolved,
                                int packageAppId,int packageInUser,boolean same,boolean installed){
            return installed&&!same&&uid>0&&callerAppId>=0&&packageAppId>=0&&resolved>=0
                &&uid==callerInUser&&resolved==packageInUser&&uid!=resolved&&callerAppId!=packageAppId;
        }
        static String describe(int packageUid,boolean same){
            if(packageUid<0)return "uid_unresolved";
            return same?"subsequent_check_matches":"resolved_different_app";
        }
    }
    // Count APK states only. Do not disclose other package names, treat a
    // numeric collision as ownership, or enumerate through a filtered UID API.
    private static void reportGuestAppIds(Object snapshot,int callerAppId,int coreAppId,int user) throws Exception {
        Class<?> state=Class.forName("com.android.server.pm.pkg.PackageState");
        Map<?,?> states=(Map<?,?>)Class.forName("com.android.server.pm.Computer").getMethod("getPackageStates").invoke(snapshot);
        if(states==null||states.size()>4096)throw new IOException("Unexpected private PMS inventory size");
        Method appId=state.getMethod("getAppId"),apex=state.getMethod("isApex"),pkg=state.getMethod("getAndroidPackage");
        Method userState=state.getMethod("getUserStateOrDefault",int.class);
        Method installed=Class.forName("com.android.server.pm.pkg.PackageUserState").getMethod("isInstalled");
        int core=0,caller=0;
        for(Object entry:states.values()){
            int id=(Integer)appId.invoke(entry);
            if(id!=callerAppId&&id!=coreAppId)continue;
            if((Boolean)apex.invoke(entry)||pkg.invoke(entry)==null||!(Boolean)installed.invoke(userState.invoke(entry,user)))continue;
            if(id==coreAppId)core++;
            if(id==callerAppId)caller++;
        }
        System.err.println("KEAL_GUEST_APP_IDS user="+user+" caller_app_id="+callerAppId+" caller_installed_apks="+caller+
            " core_app_id="+coreAppId+" core_installed_apks="+core+" source=original_PMS_snapshot numeric_match_is_authorization=no desktop_verified=no");
    }
    private static void reportAlarmPackageFailure(Throwable failure){
        try{
            int pid=android.os.Process.myPid(),uid=android.os.Process.myUid();
            if(!AlarmPackageFailure.matches(failure,pid,uid)||Binder.getCallingPid()!=pid||Binder.getCallingUid()!=uid)return;
            requirePrivateBinderTransport("alarm_failure_observation");
            Class<?> key=Class.forName("android.content.pm.PackageManagerInternal");
            Method get=Class.forName("com.android.server.LocalServices").getMethod("getService",Class.class);
            Object owner=get.invoke(null,key);
            if(owner==null||!owner.getClass().getName().equals("com.android.server.pm.PackageManagerService$PackageManagerInternalImpl"))
                throw new IOException("Original local PMS not available");
            Class<?> users=Class.forName("android.os.UserHandle");
            int user=(Integer)users.getMethod("getUserId",int.class).invoke(null,uid);
            long flags=0x10000000L;
            // isSameApp uses Computer.getPackageUid with the actual calling UID;
            // PackageManagerInternal.getPackageUid has a different caller context.
            Object snapshot=key.getMethod("snapshot").invoke(owner);
            Class<?> computer=Class.forName("com.android.server.pm.Computer");
            int resolved=(Integer)computer.getMethod("getPackageUid",String.class,long.class,int.class).invoke(snapshot,"android",flags,user);
            boolean same=(Boolean)key.getMethod("isSameApp",String.class,long.class,int.class,int.class).invoke(owner,"android",flags,uid,user);
            if(get.invoke(null,key)!=owner)throw new IOException("Original local PMS changed");
            System.err.println("KEAL_ALARM_PACKAGE_DIAGNOSTIC phase=after_original_denial package=android caller_uid="+uid+
                " user="+user+" flags=0x"+Long.toHexString(flags)+" snapshot_uid="+resolved+" isSameApp="+same+
                " observation="+AlarmPackageFailure.describe(resolved,same)+" original_exception_retained=yes desktop_verified=no");
            Object state=computer.getMethod("getPackageStateInternal",String.class).invoke(snapshot,"android");
            if(state!=null){
                Class<?> stateType=Class.forName("com.android.server.pm.pkg.PackageState");
                int appId=(Integer)stateType.getMethod("getAppId").invoke(state);
                Object userState=stateType.getMethod("getUserStateOrDefault",int.class).invoke(state,user);
                boolean installed=(Boolean)userState.getClass().getMethod("isInstalled").invoke(userState);
                System.err.println("KEAL_ALARM_PACKAGE_STATE package=android app_id="+appId+" installed="+installed+" user="+user+" desktop_verified=no");
                int callerAppId=(Integer)users.getMethod("getAppId",int.class).invoke(null,uid);
                Method forUser=users.getMethod("getUid",int.class,int.class);
                int callerInUser=(Integer)forUser.invoke(null,user,callerAppId),coreInUser=(Integer)forUser.invoke(null,user,appId);
                if(!"android".equals(stateType.getMethod("getPackageName").invoke(state))||user<0||
                   !AlarmPackageFailure.conflict(uid,callerAppId,callerInUser,resolved,appId,coreInUser,same,installed))return;
                if(get.invoke(null,key)!=owner||Binder.getCallingPid()!=pid||Binder.getCallingUid()!=uid)return;
                System.err.println("KEAL_ALARM_UID_CONFLICT pid="+pid+" caller_uid="+uid+
                    " package=android installed=yes isSameApp=false original_exception_retained=yes desktop_verified=no");
                try {reportGuestAppIds(snapshot,callerAppId,appId,user);}
                catch(Exception error){System.err.println("KEAL_GUEST_APP_IDS unavailable="+error.getClass().getName()+" desktop_verified=no");}
            }else System.err.println("KEAL_ALARM_PACKAGE_STATE package=android state=unavailable desktop_verified=no");
        }catch(Throwable diagnostic){
            System.err.println("KEAL_ALARM_OBSERVATION_FAILED error="+diagnostic+" original_exception_retained=yes desktop_verified=no");
        }
    }

    private static void installProviderMetadataClient() throws Exception {
        final Thread main=Thread.currentThread();final int pid=android.os.Process.myPid(),uid=android.os.Process.myUid();
        final Class<?> activity=Class.forName("android.app.ActivityThread"),iface=Class.forName("android.content.pm.IPackageManager");
        final Field cache=activity.getDeclaredField("sPackageManager");cache.setAccessible(true);
        final Method lookup=Class.forName("android.os.ServiceManager").getDeclaredMethod("checkService",String.class);
        final Method asInterface=Class.forName("android.content.pm.IPackageManager$Stub").getDeclaredMethod("asInterface",IBinder.class);
        Thread installer=new Thread(()->{
            try {
                long deadline=System.nanoTime()+300000000000L;
                while(System.nanoTime()<deadline){
                    IBinder binder=(IBinder)lookup.invoke(null,"package");if(binder==null){Thread.sleep(10);continue;}
                    final Object original=asInterface.invoke(null,binder);
                    if(!binder.getClass().getName().equals("com.android.server.pm.PackageManagerService$IPackageManagerImpl")||original!=binder)throw new IOException("Original concrete PMS interface unavailable");
                    final Field owner=Class.forName("com.android.server.pm.IPackageManagerBase").getDeclaredField("mService");owner.setAccessible(true);
                    final Object pm=owner.get(original);
                    if(pm==null||!pm.getClass().getName().equals("com.android.server.pm.PackageManagerService"))throw new IOException("Unexpected PMS owner");
                    prepareOriginalProviderData(new File(System.getenv("KEAL_VM_GUEST_ROOT")).getCanonicalFile(),pm);
                    final Field wizard=pm.getClass().getDeclaredField("mSetupWizardPackage");wizard.setAccessible(true);
                    final java.util.concurrent.atomic.AtomicBoolean metadataRead=new java.util.concurrent.atomic.AtomicBoolean();
                    Object adapter=Proxy.newProxyInstance(iface.getClassLoader(),new Class<?>[]{iface},(proxy,method,args)->{
                        if(method.getName().equals("toString"))return "KealVMOriginalProviderMetadataClient";
                        if(method.getName().equals("hashCode"))return System.identityHashCode(proxy);
                        if(method.getName().equals("equals"))return proxy==args[0];
                        try {
                            if(nativePrivateBinderStatus()!=0){System.err.println("KealVM_PROVIDER_METADATA_DISPATCH_REFUSED transport_unhealthy=yes Binder_owner_lookup_not_attempted=yes original_local_PMS_delegated=yes");System.err.flush();return method.invoke(original,args);}
                            boolean actualOwner=lookup.invoke(null,"package")==binder&&owner.get(original)==pm;
                            StackTraceElement[] roleFrames=Thread.currentThread().getStackTrace();
                            if("getApplicationInfo".equals(method.getName())&&args!=null&&args.length>0&&"com.android.wifi.resources".equals(args[0])){StringBuilder trace=new StringBuilder();for(StackTraceElement frame:roleFrames)trace.append(frame.getClassName()).append('#').append(frame.getMethodName()).append(';');System.err.println("KealVM_WIFI_APPLICATION_INFO_CALL args="+Arrays.toString(args)+" main="+(Thread.currentThread()==main)+" self_pid="+(Binder.getCallingPid()==pid)+" self_uid="+(Binder.getCallingUid()==uid)+" owner="+actualOwner+" stack="+trace);System.err.flush();}
                            if("getApplicationInfo".equals(method.getName())&&args!=null&&args.length==3&&
                                    "com.android.connectivity.resources".equals(args[0])&&Thread.currentThread()==main&&
                                    Binder.getCallingPid()==pid&&Binder.getCallingUid()==uid&&actualOwner&&connectivityContextDiagnosticCount++<4){
                                StringBuilder trace=new StringBuilder();for(StackTraceElement frame:roleFrames)trace.append(frame.getClassName()).append('#').append(frame.getMethodName()).append(';');
                                System.err.println("KealVM_CONNECTIVITY_APPLICATION_INFO_CALL args="+Arrays.toString(args)+" actual_uid="+uid+" original_PMS_owner_verified=yes global_visibility_exception=no stack="+trace);System.err.flush();
                            }
                            if(ConnectivityResourcesQueryGate.permits(Thread.currentThread()==main,Binder.getCallingPid()==pid,Binder.getCallingUid()==uid,actualOwner,method.getName(),args,roleFrames))return resolveOriginalConnectivityResourcesQuery(pm,args,new File(System.getenv("KEAL_VM_GUEST_ROOT")).getCanonicalFile(),uid,pid);
                            if(ConnectivityResourcesInterfaceConfigQueryGate.permits(Thread.currentThread()==main,
                                    Binder.getCallingPid()==pid,Binder.getCallingUid()==uid,actualOwner,method.getName(),args,roleFrames)){
                                System.err.println("KealVM_CONNECTIVITY_INTERFACE_CONFIG_QUERY exact_observed_constructor_read=yes actual_uid="+uid+" original_resolver_requested=yes query_does_not_change_Context_visibility=yes");System.err.flush();
                                return resolveOriginalConnectivityResourcesQuery(pm,args,new File(System.getenv("KEAL_VM_GUEST_ROOT")).getCanonicalFile(),uid,pid);
                            }
                            if(ConnectivityResourcesApplicationInfoReadGate.permits(Thread.currentThread()==main,
                                    Binder.getCallingPid()==pid,Binder.getCallingUid()==uid,actualOwner,method.getName(),args,roleFrames))
                                return readOriginalConnectivityApplicationInfoLocked(original,pm,method,args,main,pid,uid,
                                        new File(System.getenv("KEAL_VM_GUEST_ROOT")).getCanonicalFile());
                            if(ConnectivityResourcesInterfaceConfigApplicationInfoReadGate.permits(Thread.currentThread()==main,
                                    Binder.getCallingPid()==pid,Binder.getCallingUid()==uid,actualOwner,method.getName(),args,roleFrames))
                                return readOriginalConnectivityApplicationInfoLocked(original,pm,method,args,main,pid,uid,
                                        new File(System.getenv("KEAL_VM_GUEST_ROOT")).getCanonicalFile());
                            if(WifiResourcesQueryGate.permits(Thread.currentThread()==main,Binder.getCallingPid()==pid,Binder.getCallingUid()==uid,actualOwner,method.getName(),args,roleFrames))return resolveOriginalWifiResourcesQuery(pm,args,new File(System.getenv("KEAL_VM_GUEST_ROOT")).getCanonicalFile(),uid,pid);
                            if(WifiResourcesApplicationInfoGate.permits(Thread.currentThread()==main,Binder.getCallingPid()==pid,Binder.getCallingUid()==uid,actualOwner,method.getName(),args,roleFrames)){
                                android.content.pm.ApplicationInfo info=wifiResourcesApplicationInfo;
                                if(info==null||!"com.android.wifi.resources".equals(info.packageName)||info.uid==uid)throw new IOException("Original WiFi resolver ApplicationInfo unavailable or mismatched");
                                System.err.println("KealVM_WIFI_RESOURCES_APPLICATION_INFO original_resolver_object=yes exact_createPackageContext_read=yes user=0 uid="+info.uid+" guest_apex_source=yes permission_grant=no UID_override=no");System.err.flush();return info;
                            }
                            if(RoleControllerReadGate.permits(Thread.currentThread()==main,Binder.getCallingPid()==pid,Binder.getCallingUid()==uid,actualOwner,method.getName(),args==null?0:args.length,roleFrames))return readOriginalRoleControllerLocked(original,pm,method,args,main,pid,uid);
                            if(args!=null&&args.length==4&&args[0] instanceof android.content.Intent&&args[2] instanceof Long&&args[3] instanceof Integer&&RoleControllerServiceQueryGate.permits(Thread.currentThread()==main,Binder.getCallingPid()==pid,Binder.getCallingUid()==uid,actualOwner,method.getName(),((android.content.Intent)args[0]).getAction(),(Long)args[2],(Integer)args[3],roleFrames))return resolveOriginalRoleControllerService(original,pm,method,args,main,pid,uid);

                            if(ProviderMetadataGate.permits(Thread.currentThread()==main,Binder.getCallingPid()==pid,Binder.getCallingUid()==uid,actualOwner,actualOwner,method.getName(),args==null?0:args.length,Thread.currentThread().getStackTrace())){
                                prepareProviderRestrictionsClient(main);
                                Object selected=wizard.get(pm);
                                if(selected!=null&&!(selected instanceof String))throw new IOException("Original selected setup wizard type mismatch");
                                System.err.println("KealVM_PROVIDER_SETUP_METADATA original_PMS_selected_value="+selected+" original_live_owner_verified=yes caller_pid="+pid+" caller_uid="+uid+" public_system_UID_check_unchanged=yes no_permission_grant=yes metadata_read_only=yes");System.err.flush();metadataRead.set(true);return selected;
                            }
                            return method.invoke(original,args);
                        }catch(InvocationTargetException error){throw error.getCause();}
                    });
                    synchronized(activity){Object prior=cache.get(null);if(prior!=null&&prior!=original)throw new IOException("Refuse replacing foreign package cache client");cache.set(null,adapter);}
                    Object current=activity.getMethod("currentActivityThread").invoke(null);
                    Object systemContext=activity.getMethod("getSystemContext").invoke(current);
                    Object manager=Class.forName("android.content.Context").getMethod("getPackageManager").invoke(systemContext);
                    if(manager!=null&&manager.getClass().getName().equals("android.app.ApplicationPackageManager")){
                        Field client=manager.getClass().getDeclaredField("mPM");client.setAccessible(true);Object before=client.get(manager);
                        if(before!=original&&before!=adapter)throw new IOException("System context package client owner mismatch");client.set(manager,adapter);
                    }
                    Method setup=iface.getMethod("getSetupWizardPackageName");
                    for(Object denied:new Object[]{original,adapter}){
                        try { setup.invoke(denied);throw new IOException("Original system-only metadata check unexpectedly allowed nonmatching caller"); }
                        catch(InvocationTargetException expected){if(!(expected.getCause() instanceof SecurityException))throw expected;}
                    }
                    System.err.println("KealVM_PROVIDER_METADATA_NEGATIVE original_public_direct=SecurityException nonmatching_local_client=SecurityException actual_UID="+uid+" registered_Binder_identity_preserved=yes");System.err.flush();
                    System.err.println("KealVM_PROVIDER_METADATA_CLIENT_INSTALLED registered_package_service_unchanged=yes actual_UID_unchanged=yes all_nonmatching_calls_delegate=yes");System.err.flush();
                    // ActivityThread.getPackageManager and ContextImpl's first
                    // lazy cache construction may already be in flight when
                    // PMS is published. That ORIGINAL read can overwrite the
                    // local cache after our first attachment. Reattach only
                    // the same live original/our client until the exact read;
                    // never replace a foreign cache or registered service.
                    int reattached=0;
                    while(!metadataRead.get()&&main.isAlive()&&System.nanoTime()<deadline){
                        if(lookup.invoke(null,"package")!=binder)throw new IOException("Original package owner changed during metadata bootstrap");
                        synchronized(activity){Object actual=cache.get(null);if(actual!=original&&actual!=adapter)throw new IOException("Foreign package cache after installation");if(actual==original){cache.set(null,adapter);reattached++;}}
                        Object actualManager=Class.forName("android.content.Context").getMethod("getPackageManager").invoke(systemContext);
                        if(actualManager==null||!actualManager.getClass().getName().equals("android.app.ApplicationPackageManager"))throw new IOException("Unexpected system context package manager");
                        Field client=actualManager.getClass().getDeclaredField("mPM");client.setAccessible(true);Object actual=client.get(actualManager);
                        if(actual!=original&&actual!=adapter)throw new IOException("Foreign system context PM client after installation");
                        if(actual==original){client.set(actualManager,adapter);reattached++;}
                        Thread.sleep(10);
                    }
                    System.err.println("KealVM_PROVIDER_METADATA_CLIENT_OBSERVATION exact_read_observed="+metadataRead.get()+" reattached_original_lazy_cache="+reattached+" registered_service_unchanged=yes no_ready_claim=yes");System.err.flush();return;
                }
                System.err.println("KealVM_PROVIDER_METADATA_CLIENT_DEADLINE no_ready_claim=yes");
            }catch(Throwable failure){System.err.println("KealVM_PROVIDER_METADATA_CLIENT_FAILED no_ready_claim=yes");failure.printStackTrace(System.err);System.err.flush();}
        },"keal_vm-provider-metadata-client");installer.setDaemon(true);installer.start();
    }

    /** Explicit host init of same-process original SettingsProvider private
     * storage, NOT installd success. Real filesystem owner remains app UID.
     * No database/default settings, guest ownership or package grants invented. */
    private static void prepareOriginalProviderData(File root,Object pm) throws Exception {
        final String name="com.android.providers.settings";
        Object pmLocal=Class.forName("com.android.server.LocalServices").getMethod("getService",Class.class).invoke(null,Class.forName("android.content.pm.PackageManagerInternal"));
        if(pmLocal==null||!pmLocal.getClass().getName().equals("com.android.server.pm.PackageManagerService$PackageManagerInternalImpl"))throw new IOException("Original local PMS unavailable");
        Field owner=pmLocal.getClass().getDeclaredField("this$0");owner.setAccessible(true);if(owner.get(pmLocal)!=pm)throw new IOException("PMS local and public owner differ");
        Object pkg=Class.forName("android.content.pm.PackageManagerInternal").getMethod("getPackage",String.class).invoke(pmLocal,name);
        Class<?> api=Class.forName("com.android.server.pm.pkg.AndroidPackage");
        if(pkg==null||!api.isInstance(pkg)||!name.equals(api.getMethod("getPackageName").invoke(pkg))||!"system".equals(api.getMethod("getProcessName").invoke(pkg)))throw new IOException("Original same-system-process SettingsProvider metadata unavailable");
        File original=new File((String)api.getMethod("getBaseApkPath").invoke(pkg)).getCanonicalFile(),expected=new File(root,"system/priv-app/SettingsProvider/SettingsProvider.apk").getCanonicalFile();
        if(!original.equals(expected)||!original.isFile()||Files.isSymbolicLink(original.toPath())||!hash(original).equals("d9f8d42c9c09cf77eaf05d7cfe75d5e14c498d1fe656b43ae3a75e6556c86dd4"))throw new IOException("SettingsProvider original source mismatch");
        Object local=Class.forName("com.android.server.LocalServices").getMethod("getService",Class.class).invoke(null,Class.forName("com.android.server.pm.UserManagerInternal"));
        if(local==null||!local.getClass().getName().equals("com.android.server.pm.UserManagerService$LocalService"))throw new IOException("Original local user metadata unavailable");
        Method ids=local.getClass().getDeclaredMethod("getUserIds");ids.setAccessible(true);int[] users=(int[])ids.invoke(local);if(users.length==0||users.length>128)throw new IOException("User count out of bounds");
        for(int user:users){
            if(user<0)throw new IOException("Original user ID negative");
            for(String family:new String[]{"data/user_de/","data/user/"}){
                File current=PrivateRuntimeDirectory.ensure(root,family+user+"/"+name);
                System.err.println("KealVM_PRIVATE_PROVIDER_DATA actual_path="+current+" actual_fs_uid="+android.os.Process.myUid()+" original_package="+name+" original_user="+user+" original_APK_sha256="+hash(original)+" initialization_owner=host_App_private_runtime installd_success_claim=no guest_chown=no encryption_emulated=no database_created=no");System.err.flush();
            }
        }
    }

    static final class ProviderSsaidReadGate {
        static boolean permits(boolean main,boolean selfPid,boolean selfUid,boolean targetUid,boolean published,int device,String method,String permission,StackTraceElement[] frames){
            if(!main||!selfPid||!selfUid||!targetUid||!published||device!=0||!"checkUidPermission".equals(method)||!"android.permission.MANAGE_USERS".equals(permission)||frames==null)return false;
            boolean user=false,alive=false,migrate=false,provider=false,attach=false,install=false,systemProviders=false,helper=false,other=false,component=false;
            for(StackTraceElement frame:frames){String c=frame.getClassName(),op=frame.getMethodName();
                if(c.equals("com.android.server.pm.UserManagerService")){
                    if(op.equals("getUsers"))user=true;
                    if(op.startsWith("create")||op.startsWith("remove")||op.startsWith("set")||op.startsWith("grant"))return false;
                }
                if(c.equals("android.os.UserManager")&&op.equals("getAliveUsers"))alive=true;
                if(c.equals("com.android.providers.settings.SettingsProvider$SettingsRegistry")&&op.equals("syncSsaidTableOnStartLocked"))migrate=true;
                if(c.equals("com.android.providers.settings.SettingsProvider")&&op.equals("onCreate"))provider=true;
                if(c.equals("android.content.ContentProvider")&&op.equals("attachInfo"))attach=true;
                if(c.equals("android.app.ActivityThread")){if(op.equals("installProvider"))install=true;if(op.equals("installSystemProviders"))systemProviders=true;}
                if(c.equals("com.android.server.am.ContentProviderHelper")&&op.equals("installSystemProviders"))helper=true;
                if(c.equals("com.android.server.SystemServer")&&op.equals("startOtherServices"))other=true;
                if(c.equals("android.app.ActivityManager")&&op.equals("checkComponentPermission"))component=true;
            }
            return user&&alive&&migrate&&provider&&attach&&install&&systemProviders&&helper&&other&&component;
        }
    }

    /** Exact, read-only SettingsProvider package check performed by the original
     * DPM startup call Owners.load -> DeviceConfig.getBoolean. This is separate
     * from the broader set of existing original read stacks so no write or other
     * package-attribution path is admitted. */
    static final class DevicePolicyOwnersConfigReadGate {
        static boolean permits(boolean systemServerMain,boolean selfPid,boolean selfUid,boolean exactProvider,boolean originalAppOpsOwner,int actualUid,int queryUid,String method,String packageName,StackTraceElement[] frames){
            if(!systemServerMain||!selfPid||!selfUid||!exactProvider||!originalAppOpsOwner||actualUid<=0||queryUid!=actualUid||!"checkPackage".equals(method)||!"android".equals(packageName)||frames==null)return false;
            String[] required={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#resolveCallingPackage","com.android.providers.settings.SettingsProvider#reportDeviceConfigAccess","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringsForPrefixStripPrefix","android.provider.Settings$Config#getStrings","android.provider.Settings$Config#getStrings","android.provider.SettingsConfigDataStore#getProperties","android.provider.DeviceConfig#getPropertiesWithoutOverrides","android.provider.DeviceConfig#getProperties","android.provider.DeviceConfig#getProperty","android.provider.DeviceConfig#getBoolean","com.android.server.devicepolicy.Owners#load","com.android.server.devicepolicy.DevicePolicyManagerService#loadOwners","com.android.server.devicepolicy.DevicePolicyManagerService#<init>","com.android.server.devicepolicy.DevicePolicyManagerService#<init>","com.android.server.devicepolicy.DevicePolicyManagerService$Lifecycle#<init>"};
            int next=0;
            for(StackTraceElement frame:frames){
                if(frame==null)return false;
                String c=frame.getClassName(),m=frame.getMethodName();
                if((c.equals("com.android.providers.settings.SettingsProvider")||c.equals("android.provider.Settings$Config")||c.equals("android.provider.DeviceConfig"))&&(m.startsWith("put")||m.startsWith("set")||m.startsWith("delete")||m.startsWith("reset")||m.startsWith("insert")||m.startsWith("update")||m.startsWith("mutate")))return false;
                if(next<required.length&&required[next].equals(c+"#"+m))next++;
            }
            return next==required.length;
        }
    }

    /** Exact UiModeManagerService.onStart secure-setting read on the original
     * SystemServer initialization pool thread, with no Settings write admitted. */
    static final class UiModeInitPoolSecureReadGate {
        static boolean permits(boolean initPoolThread,boolean selfPid,boolean selfUid,boolean exactProvider,boolean originalAppOpsOwner,int actualUid,int queryUid,String method,String packageName,StackTraceElement[] frames){
            if(!initPoolThread||!selfPid||!selfUid||!exactProvider||!originalAppOpsOwner||actualUid<=0||queryUid!=actualUid||!"checkPackage".equals(method)||!"android".equals(packageName)||frames==null)return false;
            String[] required={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow","com.android.providers.settings.SettingsProvider#enforceSettingReadable","com.android.providers.settings.SettingsProvider#getSecureSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringForUser","android.provider.Settings$Secure#getStringForUser","android.provider.Settings$Secure#getIntForUser","com.android.server.UiModeManagerService#updateSystemProperties","com.android.server.UiModeManagerService#lambda$onStart$1","com.android.server.UiModeManagerService#$r8$lambda$QPwDb2teQBOty6gCNDQwNIaFO6w","com.android.server.UiModeManagerService$$ExternalSyntheticLambda0#run","com.android.server.SystemServerInitThreadPool#lambda$submitTask$0","com.android.server.SystemServerInitThreadPool#$r8$lambda$KBkrFsHiqcxWyjNRg1WxRI4WNHA","com.android.server.SystemServerInitThreadPool$$ExternalSyntheticLambda1#run","java.util.concurrent.Executors$RunnableAdapter#call","java.util.concurrent.FutureTask#run","java.util.concurrent.ThreadPoolExecutor#runWorker","java.util.concurrent.ThreadPoolExecutor$Worker#run","com.android.internal.util.ConcurrentUtils$1$1#run"};
            int next=0;
            for(StackTraceElement frame:frames){
                if(frame==null)return false;
                String c=frame.getClassName(),m=frame.getMethodName();
                if((c.equals("com.android.providers.settings.SettingsProvider")||c.equals("android.provider.Settings$Secure"))&&(m.startsWith("put")||m.startsWith("set")||m.startsWith("delete")||m.startsWith("reset")||m.startsWith("insert")||m.startsWith("update")||m.startsWith("mutate")))return false;
                if(next<required.length&&required[next].equals(c+"#"+m))next++;
            }
            return next==required.length;
        }
    }

    /** Watchdog's own original DropBox tag-enabled read while recording a watchdog
     * event. This narrowly protects the diagnostics path and does not suppress the
     * Watchdog action or alter its deadline. */
    static final class WatchdogDropBoxReadGate {
        private static boolean ordered(StackTraceElement[] frames,String[] required){int next=0;for(StackTraceElement frame:frames){if(frame==null)return false;if(next<required.length&&required[next].equals(frame.getClassName()+"#"+frame.getMethodName()))next++;}return next==required.length;}
        static boolean permits(boolean exactThread,boolean selfPid,boolean selfUid,boolean exactProvider,boolean originalAppOpsOwner,int actualUid,int queryUid,String method,String packageName,StackTraceElement[] frames){
            if(!exactThread||!selfPid||!selfUid||!exactProvider||!originalAppOpsOwner||actualUid<=0||queryUid!=actualUid||!"checkPackage".equals(method)||!"android".equals(packageName)||frames==null)return false;
            String[] required={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow","com.android.providers.settings.SettingsProvider#enforceSettingReadable","com.android.providers.settings.SettingsProvider#getGlobalSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringForUser","android.provider.Settings$Global#getStringForUser","android.provider.Settings$Global#getString","com.android.server.DropBoxManagerService#isTagEnabled","com.android.server.DropBoxManagerService$2#isTagEnabled","android.os.DropBoxManager#isTagEnabled","com.android.server.am.ActivityManagerService#addErrorToDropBox","com.android.server.Watchdog$1#run"};
            String[] limits={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow","com.android.providers.settings.SettingsProvider#enforceSettingReadable","com.android.providers.settings.SettingsProvider#getGlobalSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringForUser","android.provider.Settings$Global#getStringForUser","android.provider.Settings$Global#getString","android.provider.Settings$Global#getInt","com.android.server.am.ActivityManagerService$13#run","com.android.server.am.ActivityManagerService#addErrorToDropBox","com.android.server.Watchdog$1#run"};
            String[] errorEntry={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow","com.android.providers.settings.SettingsProvider#enforceSettingReadable","com.android.providers.settings.SettingsProvider#getGlobalSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringForUser","android.provider.Settings$Global#getStringForUser","android.provider.Settings$Global#getString","com.android.server.DropBoxManagerService#isTagEnabled","com.android.server.DropBoxManagerService#addEntry","com.android.server.DropBoxManagerService#addEntry","com.android.server.DropBoxManagerService#addData","com.android.server.DropBoxManagerService$2#addData","android.os.DropBoxManager#addData","android.os.DropBoxManager#addText","com.android.server.am.ActivityManagerService$13#run","com.android.server.am.ActivityManagerService#addErrorToDropBox","com.android.server.Watchdog$1#run"};
            return ordered(frames,required)||ordered(frames,limits)||ordered(frames,errorEntry);
        }
    }

    /** Exact original read of content_capture/service_explicitly_enabled while
     * SystemServer decides whether to start ContentCaptureService. */
    static final class SystemServerContentCaptureConfigReadGate {
        static boolean permits(boolean systemServerMain,boolean selfPid,boolean selfUid,boolean exactProvider,boolean originalAppOpsOwner,int actualUid,int queryUid,String method,String packageName,StackTraceElement[] frames){
            if(!systemServerMain||!selfPid||!selfUid||!exactProvider||!originalAppOpsOwner||actualUid<=0||queryUid!=actualUid||!"checkPackage".equals(method)||!"android".equals(packageName)||frames==null)return false;
            String[] required={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#resolveCallingPackage","com.android.providers.settings.SettingsProvider#reportDeviceConfigAccess","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringsForPrefixStripPrefix","android.provider.Settings$Config#getStrings","android.provider.Settings$Config#getStrings","android.provider.SettingsConfigDataStore#getProperties","android.provider.DeviceConfig#getPropertiesWithoutOverrides","android.provider.DeviceConfig#getProperties","android.provider.DeviceConfig#getProperty","com.android.server.SystemServer#startContentCaptureService","com.android.server.SystemServer#startOtherServices","com.android.server.SystemServer#run","com.android.server.SystemServer#main"};
            int next=0;
            for(StackTraceElement frame:frames){
                if(frame==null)return false;
                String c=frame.getClassName(),m=frame.getMethodName();
                if((c.equals("com.android.providers.settings.SettingsProvider")||c.equals("android.provider.Settings$Config")||c.equals("android.provider.DeviceConfig"))&&(m.startsWith("put")||m.startsWith("set")||m.startsWith("delete")||m.startsWith("reset")||m.startsWith("insert")||m.startsWith("update")||m.startsWith("mutate")))return false;
                if(next<required.length&&required[next].equals(c+"#"+m))next++;
            }
            return next==required.length;
        }
    }

    /** The platform core package is associated with this real App UID only
     * for the original system-server SettingsProvider self-read path. This is
     * not a package installation, UID change, permission grant, or AppOps
     * service replacement; every other package check delegates unchanged. */
    static final class CoreAttributionCheckPackageGate {
        private static boolean ordered(StackTraceElement[] frames,String[] required){
            int next=0;
            for(StackTraceElement frame:frames){
                if(frame==null)return false;
                String c=frame.getClassName(),m=frame.getMethodName();
                // Never adapt a write API even if a read stack surrounds it.
                if((c.equals("com.android.providers.settings.SettingsProvider")||c.equals("android.provider.Settings$Config")||c.equals("android.provider.Settings$System")||c.equals("android.provider.Settings$Secure")||c.equals("android.provider.Settings$Global")||c.equals("android.provider.DeviceConfig"))&&(m.startsWith("put")||m.startsWith("set")||m.startsWith("delete")||m.startsWith("reset")||m.startsWith("insert")||m.startsWith("update")||m.startsWith("mutate")))return false;
                if(next<required.length&&required[next].equals(c+"#"+m))next++;
            }
            return next==required.length;
        }
        static boolean permits(boolean systemServerMain,boolean selfPid,boolean selfUid,boolean exactProvider,boolean originalAppOpsOwner,int actualUid,int queryUid,String method,String packageName,StackTraceElement[] frames){
            if(!systemServerMain||!selfPid||!selfUid||!exactProvider||!originalAppOpsOwner||actualUid<=0||queryUid!=actualUid||!"checkPackage".equals(method)||!"android".equals(packageName)||frames==null)return false;
            // These are two separately observed, read-only original framework
            // stacks. Do NOT reduce this to a general package/UID exception.
            String[] global={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow","com.android.providers.settings.SettingsProvider#enforceSettingReadable","com.android.providers.settings.SettingsProvider#getGlobalSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringForUser","android.provider.Settings$Global#getStringForUser","android.provider.Settings$Global#getString","com.android.server.am.ActivityManagerConstants#updateConstants","com.android.server.am.ActivityManagerConstants#start","com.android.server.am.ContentProviderHelper#installSystemProviders","com.android.server.SystemServer#startOtherServices"};
            String[] config={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#resolveCallingPackage","com.android.providers.settings.SettingsProvider#reportDeviceConfigAccess","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringsForPrefixStripPrefix","android.provider.Settings$Config#getStrings","android.provider.Settings$Config#getStrings","android.provider.SettingsConfigDataStore#getProperties","android.provider.DeviceConfig#getPropertiesWithoutOverrides","android.provider.DeviceConfig#getProperties","com.android.server.am.ActivityManagerConstants#loadDeviceConfigConstants","com.android.server.am.ActivityManagerConstants#start","com.android.server.am.ContentProviderHelper#installSystemProviders","com.android.server.SystemServer#startOtherServices"};
            // Observed original BluetoothService construction read: the same
            // getGlobalSetting/enforceSettingReadable path as "global" but with
            // the Bluetooth stack tail instead of ActivityManagerConstants.
            // Settings.Global.getInt("bluetooth_on") from
            // BluetoothServerProxy.getBluetoothPersistedState (:67) via
            // BluetoothManagerService.isBluetoothPersistedStateOn (:709) in the
            // BluetoothService constructor. Read-only; no write API appears.
            String[] bluetoothGlobal={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow","com.android.providers.settings.SettingsProvider#enforceSettingReadable","com.android.providers.settings.SettingsProvider#getGlobalSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringForUser","android.provider.Settings$Global#getStringForUser","android.provider.Settings$Global#getString","android.provider.Settings$Global#getInt","com.android.server.bluetooth.BluetoothServerProxy#getBluetoothPersistedState","com.android.server.bluetooth.BluetoothManagerService#isBluetoothPersistedStateOn","com.android.server.bluetooth.BluetoothManagerService#<init>","com.android.server.bluetooth.BluetoothService#<init>"};
            // Observed original safe-mode detection read during
            // SystemServer.startOtherServices (:1812): WindowManagerService
            // .detectSafeMode (:5477) does Settings.Global.getInt of the
            // safe-boot state through the same read-only getGlobalSetting path.
            String[] safeMode={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow","com.android.providers.settings.SettingsProvider#enforceSettingReadable","com.android.providers.settings.SettingsProvider#getGlobalSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringForUser","android.provider.Settings$Global#getStringForUser","android.provider.Settings$Global#getString","android.provider.Settings$Global#getInt","com.android.server.wm.WindowManagerService#detectSafeMode","com.android.server.SystemServer#startOtherServices","com.android.server.SystemServer#run","com.android.server.SystemServer#main"};
            // Observed original WindowManager displayReady read while SystemServer
            // is making the default display ready. It is a Settings.Global read only.
            String[] displayReady={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow","com.android.providers.settings.SettingsProvider#enforceSettingReadable","com.android.providers.settings.SettingsProvider#getGlobalSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringForUser","android.provider.Settings$Global#getStringForUser","android.provider.Settings$Global#getString","com.android.server.wm.WindowManagerService#applyForcedPropertiesForDefaultDisplay","com.android.server.wm.WindowManagerService#displayReady","com.android.server.SystemServer#startOtherServices","com.android.server.SystemServer#run","com.android.server.SystemServer#main"};
            String[] displayReadySecure={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow","com.android.providers.settings.SettingsProvider#enforceSettingReadable","com.android.providers.settings.SettingsProvider#getSecureSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringForUser","android.provider.Settings$Secure#getStringForUser","com.android.server.wm.WindowManagerService#getForcedDisplayDensityForUserLocked","com.android.server.wm.WindowManagerService#applyForcedPropertiesForDefaultDisplay","com.android.server.wm.WindowManagerService#displayReady","com.android.server.SystemServer#startOtherServices","com.android.server.SystemServer#run","com.android.server.SystemServer#main"};
            // Original display reconfiguration read used by ActivityTaskManager to
            // decide whether to show dialogs, reached during displayReady.
            String[] displayReadyDialogSetting={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow","com.android.providers.settings.SettingsProvider#enforceSettingReadable","com.android.providers.settings.SettingsProvider#getGlobalSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringForUser","android.provider.Settings$Global#getStringForUser","android.provider.Settings$Global#getString","android.provider.Settings$Global#getInt","com.android.server.wm.ActivityTaskManagerService#shouldShowDialogs","com.android.server.wm.ActivityTaskManagerService#updateShouldShowDialogsLocked","com.android.server.wm.ActivityTaskManagerService#updateGlobalConfigurationLocked","com.android.server.wm.DisplayContent#updateDisplayOverrideConfigurationLocked","com.android.server.wm.DisplayContent#updateDisplayOverrideConfigurationLocked","com.android.server.wm.DisplayContent#sendNewConfiguration","com.android.server.wm.DisplayContent#reconfigureDisplayLocked","com.android.server.wm.WindowManagerService$$ExternalSyntheticLambda19#accept","com.android.server.wm.RootWindowContainer#forAllDisplays","com.android.server.wm.WindowManagerService#displayReady","com.android.server.SystemServer#startOtherServices","com.android.server.SystemServer#run","com.android.server.SystemServer#main"};
            String[] displayReadyGestureSensitivity={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow","com.android.providers.settings.SettingsProvider#enforceSettingReadable","com.android.providers.settings.SettingsProvider#getSecureSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringForUser","android.provider.Settings$Secure#getStringForUser","android.provider.Settings$Secure#getFloatForUser","com.android.internal.policy.GestureNavigationSettingsObserver#getLeftSensitivity","com.android.server.wm.DisplayPolicy#onConfigurationChanged","com.android.server.wm.DisplayContent#onConfigurationChanged","com.android.server.wm.ConfigurationContainer#onRequestedOverrideConfigurationChanged","com.android.server.wm.WindowContainer#onRequestedOverrideConfigurationChanged","com.android.server.wm.DisplayArea#onRequestedOverrideConfigurationChanged","com.android.server.wm.DisplayContent#onRequestedOverrideConfigurationChanged","com.android.server.wm.DisplayContent#performDisplayOverrideConfigUpdate","com.android.server.wm.RootWindowContainer#dispatchConfigurationToChild","com.android.server.wm.RootWindowContainer#dispatchConfigurationToChild","com.android.server.wm.ConfigurationContainer#onConfigurationChanged","com.android.server.wm.WindowContainer#onConfigurationChanged","com.android.server.wm.ActivityTaskManagerService#updateGlobalConfigurationLocked","com.android.server.wm.DisplayContent#updateDisplayOverrideConfigurationLocked","com.android.server.wm.DisplayContent#updateDisplayOverrideConfigurationLocked","com.android.server.wm.DisplayContent#sendNewConfiguration","com.android.server.wm.DisplayContent#reconfigureDisplayLocked","com.android.server.wm.WindowManagerService$$ExternalSyntheticLambda19#accept","com.android.server.wm.RootWindowContainer#forAllDisplays","com.android.server.wm.WindowManagerService#displayReady","com.android.server.SystemServer#startOtherServices","com.android.server.SystemServer#run","com.android.server.SystemServer#main"};
            String[] displayReadyGestureRightSensitivity={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow","com.android.providers.settings.SettingsProvider#enforceSettingReadable","com.android.providers.settings.SettingsProvider#getSecureSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringForUser","android.provider.Settings$Secure#getStringForUser","android.provider.Settings$Secure#getFloatForUser","com.android.internal.policy.GestureNavigationSettingsObserver#getRightSensitivity","com.android.server.wm.DisplayPolicy#onConfigurationChanged","com.android.server.wm.DisplayContent#onConfigurationChanged","com.android.server.wm.ConfigurationContainer#onRequestedOverrideConfigurationChanged","com.android.server.wm.WindowContainer#onRequestedOverrideConfigurationChanged","com.android.server.wm.DisplayArea#onRequestedOverrideConfigurationChanged","com.android.server.wm.DisplayContent#onRequestedOverrideConfigurationChanged","com.android.server.wm.DisplayContent#performDisplayOverrideConfigUpdate","com.android.server.wm.RootWindowContainer#dispatchConfigurationToChild","com.android.server.wm.RootWindowContainer#dispatchConfigurationToChild","com.android.server.wm.ConfigurationContainer#onConfigurationChanged","com.android.server.wm.WindowContainer#onConfigurationChanged","com.android.server.wm.ActivityTaskManagerService#updateGlobalConfigurationLocked","com.android.server.wm.DisplayContent#updateDisplayOverrideConfigurationLocked","com.android.server.wm.DisplayContent#updateDisplayOverrideConfigurationLocked","com.android.server.wm.DisplayContent#sendNewConfiguration","com.android.server.wm.DisplayContent#reconfigureDisplayLocked","com.android.server.wm.WindowManagerService$$ExternalSyntheticLambda19#accept","com.android.server.wm.RootWindowContainer#forAllDisplays","com.android.server.wm.WindowManagerService#displayReady","com.android.server.SystemServer#startOtherServices","com.android.server.SystemServer#run","com.android.server.SystemServer#main"};
            // Observed original LockSettings startup feature-flag read. This is a
            // single Settings.Global value queried while constructing the original
            // recoverable-keystore manager; it does not include any write API.
            String[] lockSettingsFeatureFlag={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow","com.android.providers.settings.SettingsProvider#enforceSettingReadable","com.android.providers.settings.SettingsProvider#getGlobalSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringForUser","android.provider.Settings$Global#getStringForUser","android.provider.Settings$Global#getString","android.util.FeatureFlagUtils#isEnabled","com.android.server.locksettings.recoverablekeystore.RecoverableKeyStoreManager#getInstance","com.android.server.locksettings.LockSettingsService$Injector#getRecoverableKeyStoreManager","com.android.server.locksettings.LockSettingsService#<init>","com.android.server.locksettings.LockSettingsService#<init>","com.android.server.locksettings.LockSettingsService$Lifecycle#onStart","com.android.server.SystemServiceManager#startService","com.android.server.SystemServer#startOtherServices"};
            // Observed original UiModeManagerService.onStart read: onStart
            // (:510) -> verifySetupWizardCompleted (:611) ->
            // setupWizardCompleteForCurrentUser (:622) reads Settings.Secure
            // "user_setup_complete" via getSecureSetting. Read-only; the
            // user_setup_complete write path is a different API and is not
            // matched here.
            String[] uiModeSecure={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow","com.android.providers.settings.SettingsProvider#enforceSettingReadable","com.android.providers.settings.SettingsProvider#getSecureSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringForUser","android.provider.Settings$Secure#getStringForUser","android.provider.Settings$Secure#getIntForUser","com.android.server.UiModeManagerService#setupWizardCompleteForCurrentUser","com.android.server.UiModeManagerService#verifySetupWizardCompleted","com.android.server.UiModeManagerService#onStart","com.android.server.SystemServiceManager#startService","com.android.server.SystemServer#startOtherServices","com.android.server.SystemServer#run","com.android.server.SystemServer#main"};
            // Observed original StorageManagerService construction read:
            // StorageManagerService.<init> (:1996) reads a DeviceConfig int
            // through the same read-only getStringsForPrefixStripPrefix path,
            // called from StorageManagerService$Lifecycle.onStart (:248).
            // This failure is non-fatal at the SystemServer level but leaves
            // StorageManagerInternal unpublished, which later makes
            // ArtManagerLocal$Injector.getStorageManager throw
            // NullPointerException at DexOptHelper.initializeArtManagerLocal
            // (:653). Read-only; no write API appears on this stack.
            String[] storageConfig={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#resolveCallingPackage","com.android.providers.settings.SettingsProvider#reportDeviceConfigAccess","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringsForPrefixStripPrefix","android.provider.Settings$Config#getStrings","android.provider.Settings$Config#getStrings","android.provider.SettingsConfigDataStore#getProperties","android.provider.DeviceConfig#getPropertiesWithoutOverrides","android.provider.DeviceConfig#getProperties","android.provider.DeviceConfig#getProperty","android.provider.DeviceConfig#getInt","com.android.server.StorageManagerService#<init>","com.android.server.StorageManagerService$Lifecycle#onStart","com.android.server.SystemServiceManager#startService","com.android.server.SystemServer#startOtherServices"};
            // Observed original DeviceIdleController.onStart read:
            // onStart (:2678) -> Injector.getConstants (:2505) ->
            // Constants.<init> (:1450) -> updateSettingsConstantLocked (:1613)
            // reads Settings.Global through getGlobalSetting. Read-only.
            String[] deviceIdleGlobal={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow","com.android.providers.settings.SettingsProvider#enforceSettingReadable","com.android.providers.settings.SettingsProvider#getGlobalSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringForUser","android.provider.Settings$Global#getStringForUser","android.provider.Settings$Global#getString","com.android.server.DeviceIdleController$Constants#updateSettingsConstantLocked","com.android.server.DeviceIdleController$Constants#<init>","com.android.server.DeviceIdleController$Injector#getConstants","com.android.server.DeviceIdleController#onStart","com.android.server.SystemServiceManager#startService","com.android.server.SystemServer#startOtherServices"};
            // Observed original DeviceIdleController$Constants.<init> (:1452)
            // DeviceConfig read, reached from the same onStart/Injector path as
            // the Global read above. Read-only getStringsForPrefixStripPrefix.
            String[] deviceIdleConfig={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#resolveCallingPackage","com.android.providers.settings.SettingsProvider#reportDeviceConfigAccess","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringsForPrefixStripPrefix","android.provider.Settings$Config#getStrings","android.provider.Settings$Config#getStrings","android.provider.SettingsConfigDataStore#getProperties","android.provider.DeviceConfig#getPropertiesWithoutOverrides","android.provider.DeviceConfig#getProperties","com.android.server.DeviceIdleController$Constants#<init>","com.android.server.DeviceIdleController$Injector#getConstants","com.android.server.DeviceIdleController#onStart","com.android.server.SystemServiceManager#startService","com.android.server.SystemServer#startOtherServices"};
            // Observed original DevicePolicyManagerService construction read:
            // Lifecycle.<init> (:1100) -> DPMService.<init> (:2106/2121) ->
            // loadConstants (:20597) -> Injector.settingsGlobalGetString
            // (:2028) reads Settings.Global through getGlobalSetting.
            // Read-only; the DPM write/put path is a different API and is
            // never matched here.
            String[] dpmGlobal={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow","com.android.providers.settings.SettingsProvider#enforceSettingReadable","com.android.providers.settings.SettingsProvider#getGlobalSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringForUser","android.provider.Settings$Global#getStringForUser","android.provider.Settings$Global#getString","com.android.server.devicepolicy.DevicePolicyManagerService$Injector#settingsGlobalGetString","com.android.server.devicepolicy.DevicePolicyManagerService#loadConstants","com.android.server.devicepolicy.DevicePolicyManagerService#<init>","com.android.server.devicepolicy.DevicePolicyManagerService$Lifecycle#<init>"};
            String[] textClassifierConfig={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#resolveCallingPackage","com.android.providers.settings.SettingsProvider#reportDeviceConfigAccess","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringsForPrefixStripPrefix","android.provider.Settings$Config#getStrings","android.provider.Settings$Config#getStrings","android.provider.SettingsConfigDataStore#getProperties","android.provider.DeviceConfig#getPropertiesWithoutOverrides","android.provider.DeviceConfig#getProperties","android.provider.DeviceConfig#getString","com.android.server.textclassifier.TextClassificationManagerService$TextClassifierSettingsListener#<init>","com.android.server.textclassifier.TextClassificationManagerService#<init>","com.android.server.textclassifier.TextClassificationManagerService#<init>","com.android.server.textclassifier.TextClassificationManagerService$Lifecycle#<init>","com.android.server.SystemServiceManager#startService","com.android.server.SystemServer#startOtherServices"};
            String[] networkStatsConfig={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#resolveCallingPackage","com.android.providers.settings.SettingsProvider#reportDeviceConfigAccess","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringsForPrefixStripPrefix","android.provider.Settings$Config#getStrings","android.provider.Settings$Config#getStrings","android.provider.SettingsConfigDataStore#getProperties","android.provider.DeviceConfig#getPropertiesWithoutOverrides","android.provider.DeviceConfig#getProperties","android.provider.DeviceConfig#getProperty","android.net.connectivity.com.android.net.module.util.DeviceConfigUtils#getDeviceConfigProperty","android.net.connectivity.com.android.net.module.util.DeviceConfigUtils#getDeviceConfigPropertyBoolean","android.net.connectivity.com.android.server.net.NetworkStatsService$Dependencies#getStoreFilesInApexData","android.net.connectivity.com.android.server.net.NetworkStatsService$Dependencies#getOrCreateStatsDir","android.net.connectivity.com.android.server.net.NetworkStatsService#<init>","android.net.connectivity.com.android.server.net.NetworkStatsService#create","com.android.server.NetworkStatsServiceInitializer#maybeCreateNetworkStatsService","com.android.server.NetworkStatsServiceInitializer#<init>","com.android.server.SystemServiceManager#startService","com.android.server.SystemServiceManager#startServiceFromJar","com.android.server.SystemServer#startOtherServices"};
            String[] wifiConfig={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#resolveCallingPackage","com.android.providers.settings.SettingsProvider#reportDeviceConfigAccess","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringsForPrefixStripPrefix","android.provider.Settings$Config#getStrings","android.provider.Settings$Config#getStrings","android.provider.SettingsConfigDataStore#getProperties","android.provider.DeviceConfig#getPropertiesWithoutOverrides","android.provider.DeviceConfig#getProperties","android.provider.DeviceConfig#getProperty","android.provider.DeviceConfig#getBoolean","com.android.server.wifi.DeviceConfigFacade#updateDeviceConfigFlags","com.android.server.wifi.DeviceConfigFacade#<init>","com.android.server.wifi.WifiInjector#<init>","com.android.server.wifi.WifiService#<init>","com.android.server.SystemServiceManager#startService","com.android.server.SystemServiceManager#startServiceFromJar","com.android.server.SystemServer#startOtherServices"};
            String[] wifiWakeupEnabledGlobal={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow","com.android.providers.settings.SettingsProvider#enforceSettingReadable","com.android.providers.settings.SettingsProvider#getGlobalSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringForUser","android.provider.Settings$Global#getStringForUser","android.provider.Settings$Global#getString","android.provider.Settings$Global#getInt","com.android.server.wifi.FrameworkFacade#getIntegerSetting","com.android.server.wifi.WakeupController#readWifiWakeupEnabledFromSettings","com.android.server.wifi.WakeupController#<init>","com.android.server.wifi.WifiInjector#<init>","com.android.server.wifi.WifiService#<init>","com.android.server.SystemServiceManager#startService","com.android.server.SystemServiceManager#startServiceFromJar","com.android.server.SystemServer#startOtherServices"};
            String[] wifiAvailableNetworksRepeatDelayGlobal={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow","com.android.providers.settings.SettingsProvider#enforceSettingReadable","com.android.providers.settings.SettingsProvider#getGlobalSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringForUser","android.provider.Settings$Global#getStringForUser","android.provider.Settings$Global#getString","android.provider.Settings$Global#getInt","com.android.server.wifi.FrameworkFacade#getIntegerSetting","com.android.server.wifi.AvailableNetworkNotifier#<init>","com.android.server.wifi.OpenNetworkNotifier#<init>","com.android.server.wifi.WifiInjector#<init>","com.android.server.wifi.WifiService#<init>","com.android.server.SystemServiceManager#startService","com.android.server.SystemServiceManager#startServiceFromJar","com.android.server.SystemServer#startOtherServices"};
            String[] wifiSatelliteRadiosGlobal={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow","com.android.providers.settings.SettingsProvider#enforceSettingReadable","com.android.providers.settings.SettingsProvider#getGlobalSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringForUser","android.provider.Settings$Global#getStringForUser","android.provider.Settings$Global#getString","com.android.server.wifi.FrameworkFacade#getStringSetting","com.android.server.wifi.WifiSettingsStore#getPersistedIsSatelliteModeSensitive","com.android.server.wifi.WifiSettingsStore#getPersistedSatelliteModeOn","com.android.server.wifi.WifiSettingsStore#<init>","com.android.server.wifi.WifiInjector#<init>","com.android.server.wifi.WifiService#<init>","com.android.server.SystemServiceManager#startService","com.android.server.SystemServiceManager#startServiceFromJar","com.android.server.SystemServer#startOtherServices"};
            String[] wifiPersistedWifiStateGlobal={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow","com.android.providers.settings.SettingsProvider#enforceSettingReadable","com.android.providers.settings.SettingsProvider#getGlobalSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringForUser","android.provider.Settings$Global#getStringForUser","android.provider.Settings$Global#getString","android.provider.Settings$Global#getInt","com.android.server.wifi.FrameworkFacade#getIntegerSetting","com.android.server.wifi.WifiSettingsStore#getPersistedWifiState","com.android.server.wifi.WifiSettingsStore#<init>","com.android.server.wifi.WifiInjector#<init>","com.android.server.wifi.WifiService#<init>","com.android.server.SystemServiceManager#startService","com.android.server.SystemServiceManager#startServiceFromJar","com.android.server.SystemServer#startOtherServices"};
            String[] wifiAirplaneModeGlobal={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow","com.android.providers.settings.SettingsProvider#enforceSettingReadable","com.android.providers.settings.SettingsProvider#getGlobalSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringForUser","android.provider.Settings$Global#getStringForUser","android.provider.Settings$Global#getString","android.provider.Settings$Global#getInt","com.android.server.wifi.FrameworkFacade#getIntegerSetting","com.android.server.wifi.WifiSettingsStore#getPersistedAirplaneModeOn","com.android.server.wifi.WifiSettingsStore#<init>","com.android.server.wifi.WifiInjector#<init>","com.android.server.wifi.WifiService#<init>","com.android.server.SystemServiceManager#startService","com.android.server.SystemServiceManager#startServiceFromJar","com.android.server.SystemServer#startOtherServices"};
            String[] wifiAndroidIdPackageInfo={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#getCallingPackageInfo","com.android.providers.settings.SettingsProvider#getSecureSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringForUser","android.provider.Settings$Secure#getStringForUser","android.provider.Settings$Secure#getString","com.android.server.wifi.WifiInjector#<init>","com.android.server.wifi.WifiService#<init>","com.android.server.SystemServiceManager#startService","com.android.server.SystemServiceManager#startServiceFromJar","com.android.server.SystemServer#startOtherServices"};
            String[] wifiAndroidId={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow","com.android.providers.settings.SettingsProvider#enforceSettingReadable","com.android.providers.settings.SettingsProvider#getSecureSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringForUser","android.provider.Settings$Secure#getStringForUser","android.provider.Settings$Secure#getString","com.android.server.wifi.WifiInjector#<init>","com.android.server.wifi.WifiService#<init>","com.android.server.SystemServiceManager#startService","com.android.server.SystemServiceManager#startServiceFromJar","com.android.server.SystemServer#startOtherServices"};
            String[] telephonyRegistryConfig={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#resolveCallingPackage","com.android.providers.settings.SettingsProvider#reportDeviceConfigAccess","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringsForPrefixStripPrefix","android.provider.Settings$Config#getStrings","android.provider.Settings$Config#getStrings","android.provider.SettingsConfigDataStore#getProperties","android.provider.DeviceConfig#getPropertiesWithoutOverrides","android.provider.DeviceConfig#getProperties","android.provider.DeviceConfig#getProperty","android.provider.DeviceConfig#getInt","com.android.server.TelephonyRegistry$ConfigurationProvider#$r8$lambda$fiLSZuDgZl0ukk9Pd8o7udet0Lc","com.android.server.TelephonyRegistry$ConfigurationProvider$$ExternalSyntheticLambda6#getOrThrow","android.os.Binder#withCleanCallingIdentity","com.android.server.TelephonyRegistry$ConfigurationProvider#getRegistrationLimit","com.android.server.TelephonyRegistry#add","com.android.server.TelephonyRegistry#addOnSubscriptionsChangedListener","android.telephony.TelephonyRegistryManager#addOnSubscriptionsChangedListener","android.telephony.SubscriptionManager#addOnSubscriptionsChangedListener","com.android.server.wifi.WifiCarrierInfoManager#<init>","com.android.server.wifi.WifiInjector#<init>","com.android.server.wifi.WifiService#<init>","com.android.server.SystemServiceManager#startService","com.android.server.SystemServiceManager#startServiceFromJar","com.android.server.SystemServer#startOtherServices"};
            if(ordered(frames,wifiWakeupEnabledGlobal)||ordered(frames,wifiAvailableNetworksRepeatDelayGlobal)||ordered(frames,wifiSatelliteRadiosGlobal)||ordered(frames,wifiPersistedWifiStateGlobal)||ordered(frames,wifiAirplaneModeGlobal)||ordered(frames,wifiAndroidIdPackageInfo)||ordered(frames,wifiAndroidId)||ordered(frames,telephonyRegistryConfig)||ordered(frames,wifiConfig)||ordered(frames,global)||ordered(frames,config)||ordered(frames,bluetoothGlobal)||ordered(frames,safeMode)||ordered(frames,displayReady)||ordered(frames,displayReadySecure)||ordered(frames,displayReadyDialogSetting)||ordered(frames,displayReadyGestureSensitivity)||ordered(frames,displayReadyGestureRightSensitivity)||ordered(frames,lockSettingsFeatureFlag)||ordered(frames,uiModeSecure)||ordered(frames,storageConfig)||ordered(frames,deviceIdleGlobal)||ordered(frames,deviceIdleConfig)||ordered(frames,dpmGlobal)||ordered(frames,textClassifierConfig)||ordered(frames,networkStatsConfig))return true;
            // Observed original VibrationSettings construction: read-only
            // Settings.System.getIntForUser, no hardware vibration or writes.
            String[] vibrator={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow","com.android.providers.settings.SettingsProvider#enforceSettingReadable","com.android.providers.settings.SettingsProvider#getSystemSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringForUser","android.provider.Settings$System#getStringForUser","android.provider.Settings$System#getIntForUser","com.android.server.vibrator.VibrationSettings#loadSystemSetting","com.android.server.vibrator.VibrationSettings#updateSettings","com.android.server.vibrator.VibrationSettings#update","com.android.server.vibrator.VibrationSettings#<init>","com.android.server.vibrator.VibratorManagerService#<init>","com.android.server.vibrator.VibratorManagerService$Lifecycle#onStart","com.android.server.SystemServiceManager#startService","com.android.server.SystemServer#startOtherServices"};
            if(ordered(frames,vibrator))return true;

            // Pinned original services.jar start() invokes these four Global
            // integer getters. This is bytecode-verified, not a wildcard for
            // arbitrary ActivityManagerConstants methods or public callers.
            for(String getter:new String[]{"updateActivityStartsLoggingEnabled","updateForegroundServiceStartsLoggingEnabled","updateForceEnablePssProfiling","updateEnableAutomaticSystemServerHeapDumps"}){
                String[] integerRead=new String[global.length+1];
                System.arraycopy(global,0,integerRead,0,12);
                integerRead[12]="android.provider.Settings$Global#getInt";
                integerRead[13]="com.android.server.am.ActivityManagerConstants#"+getter;
                System.arraycopy(global,13,integerRead,14,global.length-13);
                if(ordered(frames,integerRead))return true;
            }
            String[] developmentObserver=new String[global.length+1];
            System.arraycopy(global,0,developmentObserver,0,12);
            developmentObserver[12]="android.provider.Settings$Global#getInt";
            developmentObserver[13]="com.android.server.am.ContentProviderHelper$DevelopmentSettingsObserver#onChange";
            developmentObserver[14]="com.android.server.am.ContentProviderHelper$DevelopmentSettingsObserver#<init>";
            System.arraycopy(global,14,developmentObserver,15,global.length-14);
            if(ordered(frames,developmentObserver))return true;
            String[] mapper=new String[global.length+1];
            System.arraycopy(global,0,mapper,0,12);
            mapper[12]="com.android.server.am.SettingsToPropertiesMapper#updatePropertyFromSetting";
            mapper[13]="com.android.server.am.SettingsToPropertiesMapper#updatePropertiesFromSettings";
            mapper[14]="com.android.server.am.SettingsToPropertiesMapper#start";
            System.arraycopy(global,14,mapper,15,global.length-14);
            if(ordered(frames,mapper))return true;
            String[] freezer=new String[global.length+1];
            System.arraycopy(global,0,freezer,0,12);
            freezer[12]="com.android.server.am.CachedAppOptimizer#updateUseFreezer";
            freezer[13]="com.android.server.am.CachedAppOptimizer#init";
            freezer[14]="com.android.server.am.OomAdjuster#initSettings";
            System.arraycopy(global,14,freezer,15,global.length-14);
            if(ordered(frames,freezer))return true;
            String[] freezerConfig=new String[config.length+3];
            System.arraycopy(config,0,freezerConfig,0,14);
            freezerConfig[14]="android.provider.DeviceConfig#getProperty";
            freezerConfig[15]="android.provider.DeviceConfig#getBoolean";
            freezerConfig[16]="com.android.server.am.CachedAppOptimizer#updateUseFreezer";
            freezerConfig[17]="com.android.server.am.CachedAppOptimizer#init";
            freezerConfig[18]="com.android.server.am.OomAdjuster#initSettings";
            System.arraycopy(config,16,freezerConfig,19,config.length-16);
            if(ordered(frames,freezerConfig))return true;
            String[] deviceLifecycle=new String[config.length+1];
            System.arraycopy(config,0,deviceLifecycle,0,14);
            deviceLifecycle[14]="android.provider.DeviceConfig#getProperty";
            deviceLifecycle[15]="android.provider.DeviceConfig#getBoolean";
            deviceLifecycle[16]="com.android.server.deviceconfig.DeviceConfigInit$Lifecycle#onStart";
            deviceLifecycle[17]="com.android.server.SystemServiceManager#startService";
            deviceLifecycle[18]="com.android.server.SystemServer#startOtherServices";
            if(ordered(frames,deviceLifecycle))return true;
            // Observed original InputManagerService constructor reads exactly one
            // DeviceConfig property while SystemServer starts system services
            // (mUseDevInputEventForAudioJack). Read-only, same provider install.
            String[] inputConfig=new String[config.length+2];
            System.arraycopy(config,0,inputConfig,0,14);
            inputConfig[14]="android.provider.DeviceConfig#getProperty";
            inputConfig[15]="com.android.server.input.InputManagerService#<init>";
            inputConfig[16]="com.android.server.input.InputManagerService#<init>";
            inputConfig[17]="com.android.server.SystemServer#startOtherServices";
            inputConfig[18]="com.android.server.SystemServer#run";
            inputConfig[19]="com.android.server.SystemServer#main";
            if(ordered(frames,inputConfig))return true;
            // Observed original WindowManagerService construction reads one
            // boolean DeviceConfig flag through SynchedDeviceConfig while
            // SystemServer starts other services. Read-only provider call.
            String[] wmsConfig=new String[config.length+12];
            System.arraycopy(config,0,wmsConfig,0,14);
            wmsConfig[14]="android.provider.DeviceConfig#getProperty";
            wmsConfig[15]="android.provider.DeviceConfig#getBoolean";
            wmsConfig[16]="com.android.server.wm.SynchedDeviceConfig#isDeviceConfigFlagEnabled";
            wmsConfig[17]="com.android.server.wm.SynchedDeviceConfig#lambda$updateFlags$0";
            wmsConfig[18]="com.android.server.wm.SynchedDeviceConfig#$r8$lambda$wnSiPqxpYWD7zDbmlb4cH3CKru0";
            wmsConfig[19]="com.android.server.wm.SynchedDeviceConfig$$ExternalSyntheticLambda0#accept";
            wmsConfig[20]="java.util.concurrent.ConcurrentHashMap#forEach";
            wmsConfig[21]="com.android.server.wm.SynchedDeviceConfig#updateFlags";
            wmsConfig[22]="com.android.server.wm.SynchedDeviceConfig#-$$Nest$mupdateFlags";
            wmsConfig[23]="com.android.server.wm.SynchedDeviceConfig$SynchedDeviceConfigBuilder#build";
            wmsConfig[24]="com.android.server.wm.AppCompatConfiguration#<init>";
            wmsConfig[25]="com.android.server.wm.AppCompatConfiguration#<init>";
            wmsConfig[26]="com.android.server.wm.WindowManagerService#main";
            wmsConfig[27]="com.android.server.SystemServer#startOtherServices";
            wmsConfig[28]="com.android.server.SystemServer#run";
            wmsConfig[29]="com.android.server.SystemServer#main";
            if(ordered(frames,wmsConfig))return true;
            // Observed original InputMethodManagerService construction read:
            // InputMethodDeviceConfigs.<init> (:47) reads a DeviceConfig boolean
            // through SynchedDeviceConfig-containing config path, ending at
            // InputMethodManagerService$Lifecycle.createServiceForProduction.
            String[] imeConfig={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#resolveCallingPackage","com.android.providers.settings.SettingsProvider#reportDeviceConfigAccess","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringsForPrefixStripPrefix","android.provider.Settings$Config#getStrings","android.provider.Settings$Config#getStrings","android.provider.SettingsConfigDataStore#getProperties","android.provider.DeviceConfig#getPropertiesWithoutOverrides","android.provider.DeviceConfig#getProperties","android.provider.DeviceConfig#getProperty","android.provider.DeviceConfig#getBoolean","com.android.server.inputmethod.InputMethodDeviceConfigs#<init>","com.android.server.inputmethod.InputMethodManagerService#<init>","com.android.server.inputmethod.InputMethodManagerService$Lifecycle#createServiceForProduction","com.android.server.inputmethod.InputMethodManagerService$Lifecycle#<init>","com.android.server.SystemServiceManager#startService","com.android.server.SystemServer#startOtherServices"};
            if(ordered(frames,imeConfig))return true;
            String[] ecm=new String[config.length+3];
            System.arraycopy(config,0,ecm,0,14);
            ecm[14]="com.android.permission.jarjar.android.permission.flags.FeatureFlagsImpl#load_overrides_permissions";
            ecm[15]="com.android.permission.jarjar.android.permission.flags.FeatureFlagsImpl#enhancedConfirmationInCallApisEnabled";
            ecm[16]="com.android.permission.jarjar.android.permission.flags.Flags#enhancedConfirmationInCallApisEnabled";
            ecm[17]="com.android.ecm.EnhancedConfirmationManagerLocalImpl#<init>";
            ecm[18]="com.android.ecm.EnhancedConfirmationService#<init>";
            ecm[19]="com.android.server.SystemServiceManager#startService";
            ecm[20]="com.android.server.SystemServer#startOtherServices";
            if(ordered(frames,ecm))return true;
            // Original CoreSettingsObserver reads Secure/System/Global tables
            // and DeviceConfig only while ContentProviderHelper initializes it.
            for(String table:new String[]{"Secure","System","Global"}){
                String[] core=new String[global.length];System.arraycopy(global,0,core,0,global.length);
                core[5]="com.android.providers.settings.SettingsProvider#get"+table+"Setting";
                core[10]="android.provider.Settings$"+table+"#getStringForUser";
                core[11]="com.android.server.am.CoreSettingsObserver#populateSettings";
                core[12]="com.android.server.am.CoreSettingsObserver#sendCoreSettings";
                core[13]="com.android.server.am.CoreSettingsObserver#<init>";
                if(ordered(frames,core))return true;
            }
            for(String scalar:new String[]{"getLong","getInt","getFloat","getBoolean","getString"}){
                String[] coreConfig=new String[config.length+3];
                System.arraycopy(config,0,coreConfig,0,14);
                coreConfig[14]="android.provider.DeviceConfig#getProperty";
                coreConfig[15]="android.provider.DeviceConfig#"+scalar;
                coreConfig[16]="com.android.server.am.CoreSettingsObserver#populateSettingsFromDeviceConfig";
                coreConfig[17]="com.android.server.am.CoreSettingsObserver#sendCoreSettings";
                coreConfig[18]="com.android.server.am.CoreSettingsObserver#<init>";
                System.arraycopy(config,16,coreConfig,19,config.length-16);
                if(ordered(frames,coreConfig))return true;
            }
            // Observed original DropboxRateLimiter initialization performs
            // five DeviceConfig scalar reads under the same provider install.
            for(String scalar:new String[]{"getLong","getInt","getBoolean"}){
                String[] dropbox=new String[config.length+3];
                System.arraycopy(config,0,dropbox,0,14);
                dropbox[14]="android.provider.DeviceConfig#getProperty";
                dropbox[15]="android.provider.DeviceConfig#"+scalar;
                dropbox[16]="com.android.server.am.DropboxRateLimiter#init";
                dropbox[17]="com.android.server.am.ActivityManagerService#initDropboxRateLimiter";
                System.arraycopy(config,15,dropbox,18,config.length-15);
                // One fewer element than the loadDeviceConfigConstants path
                // replaced by getProperty/scalar/Dropbox/AMS (4 instead of 1).
                if(ordered(frames,dropbox))return true;
            }
            return false;
        }
    }
    /** Same-process original AMS error reporter only: no write permission or
     * general AppOps package alias. Background thread must be the actual AMS
     * handler object, independently verified below rather than its name. */
    static final class DropBoxAttributionGate {
        static boolean permits(boolean actualThread,boolean selfPid,boolean selfUid,boolean owner,int uid,int queryUid,String method,String pkg,StackTraceElement[] frames){
            if(!actualThread||!selfPid||!selfUid||!owner||uid<=0||queryUid!=uid||!"checkPackage".equals(method)||!"android".equals(pkg)||frames==null)return false;
            String[] required={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow","com.android.providers.settings.SettingsProvider#enforceSettingReadable","com.android.providers.settings.SettingsProvider#getGlobalSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringForUser","android.provider.Settings$Global#getStringForUser","android.provider.Settings$Global#getString","com.android.server.DropBoxManagerService#isTagEnabled","com.android.server.DropBoxManagerService$2#isTagEnabled","android.os.DropBoxManager#isTagEnabled","com.android.server.am.ActivityManagerService#addErrorToDropBox"};
            int next=0;for(StackTraceElement frame:frames){if(frame==null)return false;String c=frame.getClassName(),m=frame.getMethodName();
                if(c.equals("com.android.providers.settings.SettingsProvider")&&(m.startsWith("put")||m.startsWith("set")||m.startsWith("mutate")||m.startsWith("insert")||m.startsWith("update")||m.startsWith("delete")||m.startsWith("reset")))return false;
                if(next<required.length&&required[next].equals(c+"#"+m))next++;
            }
            if(next==required.length)return true;
            // The observed original StrictMode reporter queries tag enablement
            // on this same actual AMS handler. It does not grant writes.
            int strict=0;
            String[] tail={"com.android.server.am.ActivityManagerService#logStrictModeViolationToDropBox","com.android.server.am.ActivityManagerService#handleApplicationStrictModeViolation","android.os.StrictMode#handleApplicationStrictModeViolation","android.os.Handler#handleCallback","android.os.Handler#dispatchMessage","android.os.Looper#loop","android.os.HandlerThread#run","com.android.server.ServiceThread#run"};
            int prefix=0;for(StackTraceElement frame:frames){String item=frame.getClassName()+"#"+frame.getMethodName();if(prefix<required.length-1&&required[prefix].equals(item))prefix++;else if(prefix==required.length-1&&strict<tail.length&&tail[strict].equals(item))strict++;}
            return prefix==required.length-1&&strict==tail.length;
        }
    }
    /** Observed original InputMethodManagerService user initialization read.
     * IMS$Lifecycle.initializeUsersAsync posts lambda$initializeUsersAsync$2
     * (:1156) onto the real "android.imms2" ServiceThread, which calls
     * queryRawInputMethodServiceMap (:5205) ->
     * InputMethodUtils.getEnabledInputMethodIdsForFiltering (:268) ->
     * SecureSettingsWrapper.getString (:413) and reads Settings.Secure through
     * the read-only getSecureSetting path. That thread is not the SystemServer
     * main thread, so the main-thread-gated variant list cannot match it.
     * Only this exact read-only stack on the real IMS ServiceThread is served;
     * every other caller, method and stack still reaches the original AppOps
     * service, so no permission, package or UID is altered. */
    static final class InputMethodSecureReadGate {
        private static final String[] REQUIRED={
            "android.app.AppOpsManager#checkPackage",
            "android.content.ContentProvider#getCallingAttributionSource",
            "android.content.ContentProvider#getCallingPackage",
            "com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow",
            "com.android.providers.settings.SettingsProvider#enforceSettingReadable",
            "com.android.providers.settings.SettingsProvider#getSecureSetting",
            "com.android.providers.settings.SettingsProvider#call",
            "android.content.ContentProvider#call",
            "android.content.ContentProvider$Transport#call",
            "android.provider.Settings$NameValueCache#getStringForUser",
            "android.provider.Settings$Secure#getStringForUser",
            "com.android.server.inputmethod.SecureSettingsWrapper$UnlockedUserImpl#getString",
            "com.android.server.inputmethod.SecureSettingsWrapper$LockedUserImpl#getString",
            "com.android.server.inputmethod.SecureSettingsWrapper#getString",
            "com.android.server.inputmethod.InputMethodUtils#getEnabledInputMethodIdsForFiltering",
            "com.android.server.inputmethod.InputMethodManagerService#queryRawInputMethodServiceMap",
            "com.android.server.inputmethod.InputMethodManagerService$Lifecycle#lambda$initializeUsersAsync$2"};
        static boolean permits(boolean actualImsThread,boolean selfPid,boolean selfUid,boolean owner,int uid,int queryUid,String method,String pkg,StackTraceElement[] frames){
            if(!actualImsThread||!selfPid||!selfUid||!owner||uid<=0||queryUid!=uid||!"checkPackage".equals(method)||!"android".equals(pkg)||frames==null)return false;
            int next=0;
            for(StackTraceElement frame:frames){
                if(frame==null)return false;
                String c=frame.getClassName(),m=frame.getMethodName();
                if((c.equals("com.android.providers.settings.SettingsProvider")||c.equals("android.provider.Settings$Secure")||c.equals("android.provider.Settings$System")||c.equals("android.provider.Settings$Global"))&&(m.startsWith("put")||m.startsWith("insert")||m.startsWith("delete")||m.startsWith("set")||m.startsWith("write")||m.startsWith("update")||m.startsWith("reset")||m.startsWith("mutate")))return false;
                if(next<REQUIRED.length&&REQUIRED[next].equals(c+"#"+m))next++;
            }
            return next==REQUIRED.length;
        }
    }

    /** Observed original StorageStatsService handler read on the real
     * IoThread. StorageStatsService.<init> (:157) creates
     * StorageStatsService$H on IoThread.get().getLooper(), and
     * H.handleMessage (:644) runs isCacheQuotaCalculationsEnabled (:727),
     * which does Settings.Global.getInt. This thread is the IoThread, not
     * the SystemServer main thread, so no main-thread-gated variant matches.
     * Only this exact read-only stack on the real IoThread is served; every
     * other caller, method and stack still reaches the original AppOps
     * service. No permission, package or UID is altered. */
    static final class StorageStatsGlobalReadGate {
        private static final String[] REQUIRED={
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
            "com.android.server.usage.StorageStatsService#isCacheQuotaCalculationsEnabled",
            "com.android.server.usage.StorageStatsService$H#handleMessage",
            "android.os.Handler#dispatchMessage",
            "android.os.Looper#loopOnce",
            "android.os.Looper#loop",
            "android.os.HandlerThread#run",
            "com.android.server.ServiceThread#run"};
        static boolean permits(boolean actualIoThread,boolean selfPid,boolean selfUid,boolean owner,int uid,int queryUid,String method,String pkg,StackTraceElement[] frames){
            if(!actualIoThread||!selfPid||!selfUid||!owner||uid<=0||queryUid!=uid||!"checkPackage".equals(method)||!"android".equals(pkg)||frames==null)return false;
            int next=0;
            for(StackTraceElement frame:frames){
                if(frame==null)return false;
                String c=frame.getClassName(),m=frame.getMethodName();
                if((c.equals("com.android.providers.settings.SettingsProvider")||c.equals("android.provider.Settings$Global")||c.equals("android.provider.Settings$Secure")||c.equals("android.provider.Settings$System")||c.equals("android.provider.Settings$Config")||c.equals("android.provider.DeviceConfig"))&&(m.startsWith("put")||m.startsWith("insert")||m.startsWith("delete")||m.startsWith("set")||m.startsWith("write")||m.startsWith("update")||m.startsWith("reset")||m.startsWith("mutate")))return false;
                if(next<REQUIRED.length&&REQUIRED[next].equals(c+"#"+m))next++;
            }
            return next==REQUIRED.length;
        }
    }

    /** Observed original StrictMode violation reported from the real
     * NetworkWatchlistService ServiceThread (tid 20675 in boot54). StrictMode
     * block-guard violations can be reported from any looper thread, not only
     * from the original AMS handler thread, so the AMS-thread-only condition
     * in DropBoxAttributionGate did not match. The stack shape is still the
     * unmodified framework reporter path: DropBoxManagerService.isTagEnabled
     * is called inside ActivityManagerService.logStrictModeViolationToDropBox,
     * reached through the original IActivityManager proxy client installed by
     * installAlarmDateChangeClient (a pass-through), raised by
     * StrictMode$AndroidBlockGuardPolicy.onThreadPolicyViolation and unwound
     * on a real com.android.server.ServiceThread looper. Only that exact
     * read-only checkPackage shape is adapted; it performs no write and grants
     * nothing. */
    static final class StrictModeAnyThreadDropBoxGate {
        private static final String[] HEADED={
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
            "android.os.StrictMode#handleApplicationStrictModeViolation",
            "android.os.StrictMode$AndroidBlockGuardPolicy#onThreadPolicyViolation"};
        private static final String[] TAIL={
            "android.os.Handler#handleCallback",
            "android.os.Handler#dispatchMessage",
            "android.os.Looper#loopOnce",
            "android.os.Looper#loop",
            "android.os.HandlerThread#run",
            "com.android.server.ServiceThread#run"};
        static boolean permits(boolean serviceThread,boolean selfPid,boolean selfUid,boolean owner,int uid,int queryUid,String method,String pkg,StackTraceElement[] frames){
            if(!serviceThread||!selfPid||!selfUid||!owner||uid<=0||queryUid!=uid||!"checkPackage".equals(method)||!"android".equals(pkg)||frames==null)return false;
            if(frames.length<HEADED.length+TAIL.length)return false;
            // Must unwind on the real ServiceThread looper.
            int base=frames.length-TAIL.length;
            for(int i=0;i<TAIL.length;i++){
                StackTraceElement frame=frames[base+i];
                if(frame==null||!TAIL[i].equals(frame.getClassName()+"#"+frame.getMethodName()))return false;
            }
            int next=0;
            for(int i=0;i<base;i++){
                StackTraceElement frame=frames[i];
                if(frame==null)return false;
                String c=frame.getClassName(),m=frame.getMethodName();
                if((c.equals("com.android.providers.settings.SettingsProvider")||c.equals("android.provider.Settings$Secure")||c.equals("android.provider.Settings$System")||c.equals("android.provider.Settings$Global")||c.equals("android.provider.Settings$Config")||c.equals("android.provider.DeviceConfig"))&&(m.startsWith("put")||m.startsWith("insert")||m.startsWith("delete")||m.startsWith("set")||m.startsWith("write")||m.startsWith("update")||m.startsWith("reset")||m.startsWith("mutate")))return false;
                if(next<HEADED.length&&HEADED[next].equals(c+"#"+m))next++;
            }
            return next==HEADED.length;
        }
    }
    /** The original WindowManagerService constructor runs on the real
     * android.display ServiceThread and performs five read-only Settings.Global
     * reads: three animation-scale floats plus force_desktop_mode and the
     * display-settings path. Bytecode-verified in the pinned services.jar
     * (WindowManagerService.<init> offsets 0x0383/0x0389/0x038f/0x0398/0x03a3).
     * Only those exact observed read stacks are adapted; writes, other callers
     * and other setting tables are delegated to the original AppOps service. */
    /** Observed original DisplayPolicy construction on the SystemServer main
     * thread. DisplayPolicy.<init> line 685 calls
     * ForceShowNavBarSettingsObserver.isEnabled, which at line 81 performs one
     * read-only Settings.Secure lookup of "nav_bar_force_visible"
     * (bytecode 26e180 -> Secure.getIntForUser, which goes through
     * Secure.getStringForUser). Bytecode inspection of DisplayPolicy.<init>
     * shows this is its only Settings read: the GestureNavigationSettingsObserver
     * constructed just before it only stores fields and registers observers.
     * Only this exact stack is adapted; writes, other callers and other keys
     * still reach the original AppOps service. No permission, package or UID
     * is modified. */
    static final class DisplayPolicySecureReadGate {
        private static String[] concat(String[]... parts){
            int size=0;for(String[] part:parts)size+=part.length;
            String[] out=new String[size];int at=0;
            for(String[] part:parts){System.arraycopy(part,0,out,at,part.length);at+=part.length;}
            return out;
        }
        private static boolean isWrite(String c,String m){
            return (c.equals("com.android.providers.settings.SettingsProvider")||c.equals("android.provider.Settings$Secure")||c.equals("android.provider.Settings$System")||c.equals("android.provider.Settings$Global")||c.equals("android.provider.Settings$Config"))&&(m.startsWith("put")||m.startsWith("insert")||m.startsWith("delete")||m.startsWith("set")||m.startsWith("write")||m.startsWith("update"));
        }
        static boolean permits(boolean systemServerMain,boolean selfPid,boolean selfUid,boolean owner,int uid,int queryUid,String method,String pkg,StackTraceElement[] frames){
            if(!systemServerMain||!selfPid||!selfUid||!owner||uid<=0||queryUid!=uid||!"checkPackage".equals(method)||!"android".equals(pkg)||frames==null)return false;
            String[] suffix={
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
                // KealBootstrap.main invokes SystemServer.main reflectively;
                // these four frames are part of the real observed stack.
                "java.lang.reflect.Method#invoke",
                "keal.vm.guest.KealBootstrap#main",
                "com.android.internal.os.RuntimeInit#nativeFinishInit",
                "com.android.internal.os.RuntimeInit#main"};
            if(frames.length<suffix.length)return false;
            int base=frames.length-suffix.length;
            for(int i=0;i<suffix.length;i++){
                StackTraceElement frame=frames[base+i];
                if(frame==null)return false;
                if(isWrite(frame.getClassName(),frame.getMethodName()))return false;
                if(!suffix[i].equals(frame.getClassName()+"#"+frame.getMethodName()))return false;
            }
            String[] prefix={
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
            int next=0;
            for(int i=0;i<base;i++){
                StackTraceElement frame=frames[i];
                if(frame==null)return false;
                if(isWrite(frame.getClassName(),frame.getMethodName()))return false;
                if(next<prefix.length&&prefix[next].equals(frame.getClassName()+"#"+frame.getMethodName()))next++;
            }
            return next==prefix.length;
        }
        /** DisplayRotation.<init> line 307 -> SettingsObserver.observe line 2187
         * -> updateSettings. updateSettings performs four read-only lookups
         * (bytecode 0d1938..0d19a8):
         *   Secure "show_rotation_suggestions" (line 1617),
         *   System "user_rotation", System "accelerometer_rotation",
         *   Secure "camera_autorotate".
         * Only the first read was observed crashing; the other three are the
         * remaining reads of the same bytecode-verified method on the same
         * constructor path, covered so the fixed sequence is complete. */
        private static final String[] ROTATION_TAIL={
            // Observed real stack has TWO DisplayRotation.<init> frames:
            // DisplayRotation.java:307 (called by the observer path) and
            // DisplayRotation.java:255 (caller construction frame).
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
        private static final String[][] ROTATION_READS={
            // {provider getter, settings class, int getter, updateSettings caller}
            {"com.android.providers.settings.SettingsProvider#getSecureSetting","android.provider.Settings$Secure"},
            {"com.android.providers.settings.SettingsProvider#getSystemSetting","android.provider.Settings$System"}};
        private static boolean rotationRead(StackTraceElement[] frames,String providerGetter,String settingsClass){
            String[] suffix=concat(new String[]{
                settingsClass+"#getStringForUser",
                settingsClass+"#getIntForUser",
                "com.android.server.wm.DisplayRotation#updateSettings",
                "com.android.server.wm.DisplayRotation#-$$Nest$mupdateSettings",
                "com.android.server.wm.DisplayRotation$SettingsObserver#observe"},ROTATION_TAIL);
            if(frames.length<suffix.length)return false;
            int base=frames.length-suffix.length;
            for(int i=0;i<suffix.length;i++){
                StackTraceElement frame=frames[base+i];
                if(frame==null)return false;
                if(isWrite(frame.getClassName(),frame.getMethodName()))return false;
                if(!suffix[i].equals(frame.getClassName()+"#"+frame.getMethodName()))return false;
            }
            String[] prefix={
                "android.app.AppOpsManager#checkPackage",
                "android.content.ContentProvider#getCallingAttributionSource",
                "android.content.ContentProvider#getCallingPackage",
                "com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow",
                "com.android.providers.settings.SettingsProvider#enforceSettingReadable",
                providerGetter,
                "com.android.providers.settings.SettingsProvider#call",
                "android.content.ContentProvider#call",
                "android.content.ContentProvider$Transport#call",
                "android.provider.Settings$NameValueCache#getStringForUser"};
            int next=0;
            for(int i=0;i<base;i++){
                StackTraceElement frame=frames[i];
                if(frame==null)return false;
                if(isWrite(frame.getClassName(),frame.getMethodName()))return false;
                if(next<prefix.length&&prefix[next].equals(frame.getClassName()+"#"+frame.getMethodName()))next++;
            }
            return next==prefix.length;
        }
        /** DisplayContent.<init> line 1228 calls setWindowingMode, which fires
         * onRequestedOverrideConfigurationChanged down to
         * DisplayPolicy.onConfigurationChanged. Bytecode of that method
         * (wms 0cd7e0..0cd86e) calls exactly two Settings readers:
         *   line 1792 GestureNavigationSettingsObserver.getLeftSensitivity
         *            -> Secure.getFloatForUser "back_gesture_inset_scale_left"
         *   line 1793 GestureNavigationSettingsObserver.getRightSensitivity
         *            -> Secure.getFloatForUser "back_gesture_inset_scale_right"
         * (each getter also calls getUnscaledInset, which only reads a
         * DeviceConfig float and never touches the provider).
         * Only these exact read stacks are adapted. */
        // Two separately observed real stacks reach DisplayPolicy.onConfigurationChanged
        // during SystemServer.startOtherServices. They share the mid and the
        // bottom, but the parent-container path differs:
        //  A) boot17: DisplayContent.<init>:1228 -> setWindowingMode
        //  B) boot18: RootWindowContainer.setWindowManager:1281 -> addChild ->
        //     setParent -> DisplayContent.onParentChanged:5521
        private static final String[] CONFIG_MID={
            "com.android.server.wm.DisplayPolicy#onConfigurationChanged",
            "com.android.server.wm.DisplayContent#onConfigurationChanged",
            "com.android.server.wm.ConfigurationContainer#onRequestedOverrideConfigurationChanged",
            "com.android.server.wm.WindowContainer#onRequestedOverrideConfigurationChanged",
            "com.android.server.wm.DisplayArea#onRequestedOverrideConfigurationChanged",
            "com.android.server.wm.DisplayContent#onRequestedOverrideConfigurationChanged"};
        private static final String[] CONFIG_TAIL={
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
        private static final String[][] CONFIG_ROOTS={
            {"com.android.server.wm.ConfigurationContainer#setWindowingMode",
             "com.android.server.wm.DisplayContent#<init>"},
            {"com.android.server.wm.DisplayContent#onParentChanged",
             "com.android.server.wm.WindowContainer#setParent",
             "com.android.server.wm.WindowContainer#addChild"}};
        private static final String[] CONFIG_READS={
            "com.android.internal.policy.GestureNavigationSettingsObserver#getLeftSensitivity",
            "com.android.internal.policy.GestureNavigationSettingsObserver#getRightSensitivity"};
        private static boolean configRead(StackTraceElement[] frames,String getter){
            boolean matched=false;
            for(String[] root:CONFIG_ROOTS){
                String[] suffix=concat(new String[]{
                    "android.provider.Settings$Secure#getStringForUser",
                    "android.provider.Settings$Secure#getFloatForUser",
                    getter},CONFIG_MID,root,CONFIG_TAIL);
                if(configSuffixMatches(frames,suffix,getter)){matched=true;break;}
            }
            if(!matched)return false;
            return true;
        }
        private static boolean configSuffixMatches(StackTraceElement[] frames,String[] suffix,String getter){
            if(frames.length<suffix.length)return false;
            int base=frames.length-suffix.length;
            for(int i=0;i<suffix.length;i++){
                StackTraceElement frame=frames[base+i];
                if(frame==null)return false;
                if(isWrite(frame.getClassName(),frame.getMethodName()))return false;
                if(!suffix[i].equals(frame.getClassName()+"#"+frame.getMethodName()))return false;
            }
            String[] prefix={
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
            int next=0;
            for(int i=0;i<base;i++){
                StackTraceElement frame=frames[i];
                if(frame==null)return false;
                if(isWrite(frame.getClassName(),frame.getMethodName()))return false;
                if(next<prefix.length&&prefix[next].equals(frame.getClassName()+"#"+frame.getMethodName()))next++;
            }
            return next==prefix.length;
        }
        static boolean permitsDisplayPolicyConfiguration(boolean systemServerMain,boolean selfPid,boolean selfUid,boolean owner,int uid,int queryUid,String method,String pkg,StackTraceElement[] frames){
            if(!systemServerMain||!selfPid||!selfUid||!owner||uid<=0||queryUid!=uid||!"checkPackage".equals(method)||!"android".equals(pkg)||frames==null)return false;
            for(String getter:CONFIG_READS)if(configRead(frames,getter))return true;
            return false;
        }
        static boolean permitsRotation(boolean systemServerMain,boolean selfPid,boolean selfUid,boolean owner,int uid,int queryUid,String method,String pkg,StackTraceElement[] frames){
            if(!systemServerMain||!selfPid||!selfUid||!owner||uid<=0||queryUid!=uid||!"checkPackage".equals(method)||!"android".equals(pkg)||frames==null)return false;
            for(String[] read:ROTATION_READS)if(rotationRead(frames,read[0],read[1]))return true;
            return false;
        }
    }
    /** Observed original Task construction on the SystemServer main thread:
     * RootWindowContainer.setWindowManager line 1288 calls
     * TaskDisplayArea.getOrCreateRootHomeTask -> createRootTask -> Task$Builder.build
     * -> buildInner -> Task.<init> (Task.java:0) -> Task.<init> (Task.java:671)
     * -> Task.setIntent line 1010, which performs one read-only
     * Settings.Secure lookup "user_setup_complete" through
     * Secure.getIntForUser (Secure.java:7352). Bytecode scan of the whole Task
     * class found this as its only Settings read (wms 12095a). The real stack
     * carries two Task#<init> frames and two TaskDisplayArea#createRootTask
     * frames; both are pinned. Only this exact read stack is adapted; writes,
     * other callers and other keys still reach the original AppOps service and
     * no permission, package or UID is altered. */
    /** Observed original UiThread path during SystemServer.startOtherServices:
     * WindowManagerService$5.run (WindowManagerService.java:1228) ->
     * PhoneWindowManager.init:2250/2275 ->
     * PhoneWindowManager$Injector.getAccessibilityShortcutController:2208 ->
     * AccessibilityShortcutController.<init>:200 ->
     * UserSetupCompleteObserver.<init>:686 -> isUserSetupComplete:692, which
     * reads Settings.Secure "user_setup_complete" once via getIntForUser
     * (bytecode 4f97ec). Bytecode of AccessibilityShortcutController.<init>
     * only registers content observers; this observer is its only value read.
     * The real android.ui ServiceThread identity is verified through the
     * original UiThread.getHandler() singleton, not by thread name. Exact
     * stack only; writes, other callers and other keys delegate to original
     * AppOps; no permission, package or UID is altered. */
    static final class UiThreadAccessibilitySetupSecureReadGate {
        private static boolean isWrite(String c,String m){
            return (c.equals("com.android.providers.settings.SettingsProvider")||c.equals("android.provider.Settings$Secure")||c.equals("android.provider.Settings$System")||c.equals("android.provider.Settings$Global")||c.equals("android.provider.Settings$Config"))&&(m.startsWith("put")||m.startsWith("insert")||m.startsWith("delete")||m.startsWith("set")||m.startsWith("write")||m.startsWith("update"));
        }
        static boolean permits(boolean actualUiThread,boolean selfPid,boolean selfUid,boolean owner,int uid,int queryUid,String method,String pkg,StackTraceElement[] frames){
            if(!actualUiThread||!selfPid||!selfUid||!owner||uid<=0||queryUid!=uid||!"checkPackage".equals(method)||!"android".equals(pkg)||frames==null)return false;
            // Three bytecode-verified read variants run on this same path.
            String[][] variants={
                // UserSetupCompleteObserver.<init>:686 -> isUserSetupComplete:692
                {"android.provider.Settings$Secure#getStringForUser",
                 "android.provider.Settings$Secure#getIntForUser",
                 "com.android.internal.accessibility.AccessibilityShortcutController$UserSetupCompleteObserver#isUserSetupComplete",
                 "com.android.internal.accessibility.AccessibilityShortcutController$UserSetupCompleteObserver#<init>",
                 "com.android.internal.accessibility.AccessibilityShortcutController#<init>"},
                // AccessibilityShortcutController.<init>:220 -> setCurrentUser:225
                // -> onSettingsChanged:241 -> hasShortcutTarget:558
                // (Secure.getStringForUser, bytecode 4f9bf4)
                {"android.provider.Settings$Secure#getStringForUser",
                 "com.android.internal.accessibility.AccessibilityShortcutController#hasShortcutTarget",
                 "com.android.internal.accessibility.AccessibilityShortcutController#onSettingsChanged",
                 "com.android.internal.accessibility.AccessibilityShortcutController#setCurrentUser",
                 "com.android.internal.accessibility.AccessibilityShortcutController#<init>"},
                // onSettingsChanged:244/:247 integer reads
                // (accessibility_shortcut_dialog_shown, accessibility_shortcut_on_lock_screen)
                {"android.provider.Settings$Secure#getStringForUser",
                 "android.provider.Settings$Secure#getIntForUser",
                 "com.android.internal.accessibility.AccessibilityShortcutController#onSettingsChanged",
                 "com.android.internal.accessibility.AccessibilityShortcutController#setCurrentUser",
                 "com.android.internal.accessibility.AccessibilityShortcutController#<init>"}};
            String[] tail={
                "com.android.server.policy.PhoneWindowManager$Injector#getAccessibilityShortcutController",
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
            boolean suffixOk=false;int base=-1;
            for(String[] variant:variants){
                String[] suffix=new String[variant.length+tail.length];
                System.arraycopy(variant,0,suffix,0,variant.length);
                System.arraycopy(tail,0,suffix,variant.length,tail.length);
                if(frames.length<suffix.length)continue;
                int start=frames.length-suffix.length;boolean ok=true;
                for(int i=0;i<suffix.length;i++){
                    StackTraceElement frame=frames[start+i];
                    if(frame==null||isWrite(frame.getClassName(),frame.getMethodName())||!suffix[i].equals(frame.getClassName()+"#"+frame.getMethodName())){ok=false;break;}
                }
                if(ok){suffixOk=true;base=start;break;}
            }
            if(!suffixOk)return false;
            String[] prefix={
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
            int next=0;
            for(int i=0;i<base;i++){
                StackTraceElement frame=frames[i];
                if(frame==null)return false;
                if(isWrite(frame.getClassName(),frame.getMethodName()))return false;
                if(next<prefix.length&&prefix[next].equals(frame.getClassName()+"#"+frame.getMethodName()))next++;
            }
            return next==prefix.length;
        }
    }
    static final class TaskIntentSecureReadGate {
        private static boolean isWrite(String c,String m){
            return (c.equals("com.android.providers.settings.SettingsProvider")||c.equals("android.provider.Settings$Secure")||c.equals("android.provider.Settings$System")||c.equals("android.provider.Settings$Global")||c.equals("android.provider.Settings$Config"))&&(m.startsWith("put")||m.startsWith("insert")||m.startsWith("delete")||m.startsWith("set")||m.startsWith("write")||m.startsWith("update"));
        }
        static boolean permits(boolean systemServerMain,boolean selfPid,boolean selfUid,boolean owner,int uid,int queryUid,String method,String pkg,StackTraceElement[] frames){
            if(!systemServerMain||!selfPid||!selfUid||!owner||uid<=0||queryUid!=uid||!"checkPackage".equals(method)||!"android".equals(pkg)||frames==null)return false;
            String[] suffix={
                "android.provider.Settings$Secure#getStringForUser",
                "android.provider.Settings$Secure#getIntForUser",
                "com.android.server.wm.Task#setIntent",
                "com.android.server.wm.Task#<init>",
                "com.android.server.wm.Task#<init>",
                "com.android.server.wm.Task$Builder#buildInner",
                "com.android.server.wm.Task$Builder#build",
                "com.android.server.wm.TaskDisplayArea#createRootTask",
                "com.android.server.wm.TaskDisplayArea#createRootTask",
                "com.android.server.wm.TaskDisplayArea#getOrCreateRootHomeTask",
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
            if(frames.length<suffix.length)return false;
            int base=frames.length-suffix.length;
            for(int i=0;i<suffix.length;i++){
                StackTraceElement frame=frames[base+i];
                if(frame==null)return false;
                if(isWrite(frame.getClassName(),frame.getMethodName()))return false;
                if(!suffix[i].equals(frame.getClassName()+"#"+frame.getMethodName()))return false;
            }
            String[] prefix={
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
            int next=0;
            for(int i=0;i<base;i++){
                StackTraceElement frame=frames[i];
                if(frame==null)return false;
                if(isWrite(frame.getClassName(),frame.getMethodName()))return false;
                if(next<prefix.length&&prefix[next].equals(frame.getClassName()+"#"+frame.getMethodName()))next++;
            }
            return next==prefix.length;
        }
    }
    /** Original PhoneWindowManager.updateSettings(Handler) runs on the real
     * android.ui thread while WindowManagerService constructs PhoneWindowManager
     * and performs 22 read-only Settings lookups (bytecode 3ed83c..3edbd8 in the
     * original services.jar classes2.dex).
     *
     * Every one of the 22 keys stays inside its own provider namespace: none of
     * them is listed in Settings$System.MOVED_TO_*, Settings$Secure.MOVED_TO_*
     * or Settings$Global.MOVED_TO_*. That was verified by reading the
     * const-string / HashSet.add / sput-object order inside each original
     * <clinit>; end_button_behavior and screen_off_timeout only appear in
     * System.PUBLIC_SETTINGS, and default_input_method only in
     * Secure.INSTANT_APP_SETTINGS. So the provider side is exactly
     * getSystemSetting, getSecureSetting or getGlobalSetting and never crosses
     * namespaces.
     *
     * Observed getter chains (dexdump-verified):
     *   System.getIntForUser -> System.getStringForUser -> NameValueCache
     *   Secure.getIntForUser -> Secure.getStringForUser -> NameValueCache
     *   Secure.getStringForUser -> NameValueCache
     *   Global.getInt  -> Global.getString -> Global.getStringForUser -> NameValueCache
     *   Global.getLong -> Global.getString -> Global.getStringForUser -> NameValueCache
     *
     * Only these five exact observed read stacks are adapted, only on the actual
     * UiThread, and only when the caller really is this process with its own
     * unmodified UID. No write API is ever adapted, no setting is written, no
     * permission is granted and no UID is substituted; every nonmatching call
     * delegates to the original AppOps service unchanged. */
    static final class PhoneWindowManagerSettingsReadGate {
        private static boolean isWrite(String c,String m){
            return (c.equals("com.android.providers.settings.SettingsProvider")||c.equals("android.provider.Settings$Secure")||c.equals("android.provider.Settings$System")||c.equals("android.provider.Settings$Global")||c.equals("android.provider.Settings$Config")||c.equals("android.provider.DeviceConfig"))&&(m.startsWith("put")||m.startsWith("insert")||m.startsWith("delete")||m.startsWith("set")||m.startsWith("write")||m.startsWith("update")||m.startsWith("reset")||m.startsWith("mutate"));
        }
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
        /** Getter chains, each immediately followed by TAIL. */
        private static final String[][] READS={
            // Settings.System end_button_behavior and screen_off_timeout:
            // two reads, one chain.
            {"android.provider.Settings$System#getStringForUser","android.provider.Settings$System#getIntForUser"},
            // Settings.Secure incall_power_button_behavior, incall_back_button_behavior,
            // system_navigation_keys_enabled, volume_hush_gesture, wake_gesture_enabled,
            // stylus_buttons_enabled, nav_bar_kids_mode: seven reads, one chain.
            {"android.provider.Settings$Secure#getStringForUser","android.provider.Settings$Secure#getIntForUser"},
            // Settings.Secure default_input_method: direct string read.
            {"android.provider.Settings$Secure#getStringForUser"},
            // Settings.Global eleven getInt reads (power_button_*,
            // key_chord_power_volume_up, stem_primary_button_*,
            // power_button_suppression_delay_after_gesture_wake).
            {"android.provider.Settings$Global#getStringForUser","android.provider.Settings$Global#getString","android.provider.Settings$Global#getInt"},
            // Settings.Global power_button_long_press_duration_ms getLong read.
            {"android.provider.Settings$Global#getStringForUser","android.provider.Settings$Global#getString","android.provider.Settings$Global#getLong"},
            // Observed in boot23: updateSettings(Handler) line 3004 calls
            // updateWakeGestureListenerLp, which calls shouldEnableWakeGestureLp
            // (line 3143) and getLidBehavior (line 1387), which reads
            // Settings.Global "lid_behavior" through getInt (bytecode 3e7b62,
            // Global.getInt -> Global.getString at 3e7b40..3e7b6a). Same
            // updateSettings tail; the helper frames are pinned exactly.
            {"android.provider.Settings$Global#getStringForUser","android.provider.Settings$Global#getString","android.provider.Settings$Global#getInt",
             "com.android.server.policy.PhoneWindowManager#getLidBehavior",
             "com.android.server.policy.PhoneWindowManager#shouldEnableWakeGestureLp",
             "com.android.server.policy.PhoneWindowManager#updateWakeGestureListenerLp"}};
        /** Provider-side frames, matched as an ordered subsequence ending at the
         * shared NameValueCache call. The getSystemSetting/getSecureSetting/
         * getGlobalSetting frame differs per namespace and is pinned from the
         * matched getter chain, so a stack that reaches the wrong provider
         * branch cannot satisfy this gate. */
        private static final String[] PROVIDER_HEAD={
            "android.app.AppOpsManager#checkPackage",
            "android.content.ContentProvider#getCallingAttributionSource",
            "android.content.ContentProvider#getCallingPackage",
            "com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow",
            "com.android.providers.settings.SettingsProvider#enforceSettingReadable"};
        static boolean permits(boolean actualUiThread,boolean selfPid,boolean selfUid,boolean owner,int uid,int queryUid,String method,String pkg,StackTraceElement[] frames){
            if(!actualUiThread||!selfPid||!selfUid||!owner||uid<=0||queryUid!=uid||!"checkPackage".equals(method)||!"android".equals(pkg)||frames==null)return false;
            int base=-1;
            for(String[] read:READS){
                int size=read.length+TAIL.length;
                if(frames.length<size)continue;
                int start=frames.length-size;boolean ok=true;
                for(int i=0;i<size;i++){
                    StackTraceElement frame=frames[start+i];
                    if(frame==null||isWrite(frame.getClassName(),frame.getMethodName())){ok=false;break;}
                    String expected=i<read.length?read[i]:TAIL[i-read.length];
                    if(!expected.equals(frame.getClassName()+"#"+frame.getMethodName())){ok=false;break;}
                }
                if(ok){base=start;break;}
            }
            if(base<0)return false;
            String first=frames[base].getClassName();
            String branch=first.equals("android.provider.Settings$System")?"com.android.providers.settings.SettingsProvider#getSystemSetting":first.equals("android.provider.Settings$Global")?"com.android.providers.settings.SettingsProvider#getGlobalSetting":"com.android.providers.settings.SettingsProvider#getSecureSetting";
            String[] prefix=new String[PROVIDER_HEAD.length+4];
            System.arraycopy(PROVIDER_HEAD,0,prefix,0,PROVIDER_HEAD.length);
            prefix[PROVIDER_HEAD.length]=branch;
            prefix[PROVIDER_HEAD.length+1]="com.android.providers.settings.SettingsProvider#call";
            prefix[PROVIDER_HEAD.length+2]="android.content.ContentProvider#call";
            prefix[PROVIDER_HEAD.length+3]="android.provider.Settings$NameValueCache#getStringForUser";
            int next=0;
            for(int i=0;i<base;i++){
                StackTraceElement frame=frames[i];
                if(frame==null)return false;
                if(isWrite(frame.getClassName(),frame.getMethodName()))return false;
                if(next<prefix.length&&prefix[next].equals(frame.getClassName()+"#"+frame.getMethodName()))next++;
            }
            return next==prefix.length;
        }
    }
    /** Observed original Bluetooth bootstrap settings reads.
     * BluetoothService.<init> builds BluetoothManagerService, which reads
     * exactly three Settings.Secure keys through BluetoothServerProxy:
     * bluetooth_addr_valid (getInt), bluetooth_name and bluetooth_address
     * (getString). Bytecode check: BluetoothServerProxy.settingsSecureGetString
     * is a single Settings$Secure.getString call, and
     * loadStoredNameAndAddress contains no put/set/delete call. This gate
     * matches that exact read-only stack only; any write frame, any other
     * getter chain or any deeper caller falls through to the original
     * rejection. */
    static final class BluetoothSettingsReadGate {
        private static boolean isWrite(String c,String m){
            return (c.equals("com.android.providers.settings.SettingsProvider")||c.equals("android.provider.Settings$Secure")||c.equals("android.provider.Settings$System")||c.equals("android.provider.Settings$Global")||c.equals("android.provider.Settings$Config")||c.equals("android.provider.DeviceConfig"))&&(m.startsWith("put")||m.startsWith("set")||m.startsWith("delete")||m.startsWith("reset")||m.startsWith("insert")||m.startsWith("update")||m.startsWith("mutate"));
        }
        private static boolean ordered(StackTraceElement[] frames,String[] required){
            int next=0;
            for(StackTraceElement frame:frames){
                if(frame==null)return false;
                String c=frame.getClassName(),m=frame.getMethodName();
                if(isWrite(c,m))return false;
                if(next<required.length&&required[next].equals(c+"#"+m))next++;
            }
            return next==required.length;
        }
        static boolean permits(boolean systemServerMain,boolean selfPid,boolean selfUid,boolean owner,int uid,int queryUid,String method,String pkg,StackTraceElement[] frames){
            if(!systemServerMain||!selfPid||!selfUid||!owner||uid<=0||queryUid!=uid||!"checkPackage".equals(method)||!"android".equals(pkg)||frames==null)return false;
            String[] stringRead={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow","com.android.providers.settings.SettingsProvider#enforceSettingReadable","com.android.providers.settings.SettingsProvider#getSecureSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringForUser","android.provider.Settings$Secure#getStringForUser","android.provider.Settings$Secure#getString","com.android.server.bluetooth.BluetoothServerProxy#settingsSecureGetString","com.android.server.bluetooth.BluetoothManagerService#loadStoredNameAndAddress","com.android.server.bluetooth.BluetoothManagerService#<init>","com.android.server.bluetooth.BluetoothService#<init>","com.android.server.SystemServiceManager#startService","com.android.server.SystemServer#startOtherServices"};
            if(ordered(frames,stringRead))return true;
            String[] intRead=new String[stringRead.length+1];
            System.arraycopy(stringRead,0,intRead,0,11);
            intRead[11]="android.provider.Settings$Secure#getInt";
            System.arraycopy(stringRead,11,intRead,12,stringRead.length-11);
            if(ordered(frames,intRead))return true;
            // Original BluetoothManagerService.isBluetoothPersistedStateOn reads
            // one Global int ("bluetooth_on") through the same proxy.
            String[] globalInt={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow","com.android.providers.settings.SettingsProvider#enforceSettingReadable","com.android.providers.settings.SettingsProvider#getGlobalSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringForUser","android.provider.Settings$Global#getStringForUser","android.provider.Settings$Global#getString","android.provider.Settings$Global#getInt","com.android.server.bluetooth.BluetoothServerProxy#getBluetoothPersistedState","com.android.server.bluetooth.BluetoothManagerService#isBluetoothPersistedStateOn","com.android.server.bluetooth.BluetoothManagerService#<init>","com.android.server.bluetooth.BluetoothService#<init>","com.android.server.SystemServiceManager#startService","com.android.server.SystemServer#startOtherServices"};
            if(ordered(frames,globalInt))return true;
            // Original IpConnectivityMetrics.initBuffer reads one Global int
            // ("connectivity_metrics_buffer_size", default 2000) through a
            // synthetic ToIntFunction while SystemServer starts other services.
            // Bytecode check: that lambda performs a single Settings$Global.getInt
            // and no write call.
            String[] metricsInt={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow","com.android.providers.settings.SettingsProvider#enforceSettingReadable","com.android.providers.settings.SettingsProvider#getGlobalSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringForUser","android.provider.Settings$Global#getStringForUser","android.provider.Settings$Global#getString","android.provider.Settings$Global#getInt","com.android.server.connectivity.IpConnectivityMetrics#$r8$lambda$vBvdubbZbE8NJB5mMZ6KhHRxliM","com.android.server.connectivity.IpConnectivityMetrics$$ExternalSyntheticLambda0#applyAsInt","com.android.server.connectivity.IpConnectivityMetrics#bufferCapacity","com.android.server.connectivity.IpConnectivityMetrics#initBuffer","com.android.server.connectivity.IpConnectivityMetrics#<init>","com.android.server.SystemServiceManager#startService","com.android.server.SystemServer#startOtherServices"};
            if(ordered(frames,metricsInt))return true;
            // Original NetworkWatchlistService$Lifecycle.onStart reads one
            // Global int ("network_watchlist_enabled", default 1). Bytecode
            // check: a single Settings$Global.getInt call, no write.
            String[] watchlistInt={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow","com.android.providers.settings.SettingsProvider#enforceSettingReadable","com.android.providers.settings.SettingsProvider#getGlobalSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringForUser","android.provider.Settings$Global#getStringForUser","android.provider.Settings$Global#getString","android.provider.Settings$Global#getInt","com.android.server.net.watchlist.NetworkWatchlistService$Lifecycle#onStart","com.android.server.SystemServiceManager#startService","com.android.server.SystemServer#startOtherServices"};
            return ordered(frames,watchlistInt);
        }
    }

    static final class WindowManagerServiceSettingsReadGate {
        private static String[] concat(String[]... parts){
            int size=0;for(String[] part:parts)size+=part.length;
            String[] out=new String[size];int at=0;
            for(String[] part:parts){System.arraycopy(part,0,out,at,part.length);at+=part.length;}
            return out;
        }
        private static boolean isWrite(String c,String m){
            return (c.equals("com.android.providers.settings.SettingsProvider")||c.equals("android.provider.Settings$Secure")||c.equals("android.provider.Settings$System")||c.equals("android.provider.Settings$Global")||c.equals("android.provider.Settings$Config")||c.equals("android.provider.DeviceConfig"))&&(m.startsWith("put")||m.startsWith("set")||m.startsWith("delete")||m.startsWith("reset")||m.startsWith("insert")||m.startsWith("update")||m.startsWith("mutate"));
        }
        /** True when the frames END with exactly this sequence. The observed
         * original stack ends at ServiceThread#run, so a truncated stack, a
         * deeper stack, or a different getter chain cannot match. */
        private static boolean suffixMatches(StackTraceElement[] frames,String[] suffix){
            if(frames.length<suffix.length)return false;
            int base=frames.length-suffix.length;
            for(int i=0;i<suffix.length;i++){
                StackTraceElement frame=frames[base+i];
                if(frame==null)return false;
                if(isWrite(frame.getClassName(),frame.getMethodName()))return false;
                if(!suffix[i].equals(frame.getClassName()+"#"+frame.getMethodName()))return false;
            }
            return true;
        }
        /** The provider-side prefix is matched as an ordered subsequence in the
         * remaining frames because the caller frames above checkPackage vary
         * with the reflective/proxy entry path. */
        private static boolean prefixMatches(StackTraceElement[] frames,int limit,String[] prefix){
            int next=0;
            for(int i=0;i<limit;i++){
                StackTraceElement frame=frames[i];
                if(frame==null)return false;
                if(isWrite(frame.getClassName(),frame.getMethodName()))return false;
                if(next<prefix.length&&prefix[next].equals(frame.getClassName()+"#"+frame.getMethodName()))next++;
            }
            return next==prefix.length;
        }
        static boolean permits(boolean actualDisplayThread,boolean selfPid,boolean selfUid,boolean owner,int uid,int queryUid,String method,String pkg,StackTraceElement[] frames){
            if(!actualDisplayThread||!selfPid||!selfUid||!owner||uid<=0||queryUid!=uid||!"checkPackage".equals(method)||!"android".equals(pkg)||frames==null)return false;
            String[] head={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow","com.android.providers.settings.SettingsProvider#enforceSettingReadable","com.android.providers.settings.SettingsProvider#getGlobalSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringForUser","android.provider.Settings$Global#getStringForUser"};
            String[] tail={"com.android.server.wm.WindowManagerService#<init>","com.android.server.wm.WindowManagerService#$r8$lambda$VwTskmAqpw-fhK_H0R-XQrhQHmE","com.android.server.wm.WindowManagerService$$ExternalSyntheticLambda0#run","android.os.Handler$BlockingRunnable#run","android.os.Handler#handleCallback","android.os.Handler#dispatchMessage","android.os.Looper#loopOnce","android.os.Looper#loop","android.os.HandlerThread#run","com.android.server.ServiceThread#run"};
            // BlurController.<init> line 92 calls getBlurDisabledSetting(), which
            // at line 147 reads Settings.Global "disable_window_blurs" once
            // (bytecode 0b0ff6). Same WindowManagerService construction.
            // Global.getInt calls Global.getString first (bytecode 302eb8), so
            // the observed stack carries that frame; pin it so a stack with the
            // string-read frame missing cannot satisfy this exact gate.
            String[] blurSuffix=concat(new String[]{"android.provider.Settings$Global#getString","android.provider.Settings$Global#getInt","com.android.server.wm.BlurController#getBlurDisabledSetting","com.android.server.wm.BlurController#<init>"},tail);
            if(suffixMatches(frames,blurSuffix)&&prefixMatches(frames,frames.length-blurSuffix.length,head))return true;
            String stringFrame="android.provider.Settings$Global#getString";
            String floatFrame="android.provider.Settings$Global#getFloat";
            String intFrame="android.provider.Settings$Global#getInt";
            // The three animation-scale getters, each with its exact frame.
            for(String getter:new String[]{"getWindowAnimationScaleSetting","getTransitionAnimationScaleSetting","getAnimatorDurationScaleSetting"}){
                String[] body={stringFrame,floatFrame,"com.android.server.wm.WindowManagerService#"+getter};
                String[] suffix=concat(body,tail);
                if(!suffixMatches(frames,suffix))continue;
                if(prefixMatches(frames,frames.length-suffix.length,head))return true;
            }
            // force_desktop_mode_on_external_displays: the original
            // Global.getInt(ContentResolver,String,int) calls Global.getString
            // first (bytecode 302eb8), so the observed stack keeps that frame.
            String[] intSuffix=concat(new String[]{stringFrame,intFrame},tail);
            if(suffixMatches(frames,intSuffix)&&prefixMatches(frames,frames.length-intSuffix.length,head))return true;
            // wm_display_settings_path: a plain getString with no scale getter after it.
            String[] stringSuffix=concat(new String[]{stringFrame},tail);
            if(suffixMatches(frames,stringSuffix)&&prefixMatches(frames,frames.length-stringSuffix.length,head))return true;
            // HighRefreshRateDenylist.<init> (bytecode 0dad1e, line 53) reads one
            // DeviceConfig property ("display_manager"/"high_refresh_rate_blacklist")
            // during the same WindowManagerService construction. The provider side
            // uses the DeviceConfig prefix-read chain, not the getString chain.
            String[] configHead={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#resolveCallingPackage","com.android.providers.settings.SettingsProvider#reportDeviceConfigAccess","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringsForPrefixStripPrefix","android.provider.Settings$NameValueCache#-$$Nest$mgetStringsForPrefixStripPrefix","android.provider.Settings$Config#getStrings","android.provider.Settings$Config#getStrings","android.provider.SettingsConfigDataStore#getProperties","android.provider.DeviceConfig#getPropertiesWithoutOverrides","android.provider.DeviceConfig#getProperties","android.provider.DeviceConfig#getProperty"};
            String[] denylistSuffix=concat(new String[]{"android.provider.DeviceConfigInterface$1#getProperty","com.android.server.wm.HighRefreshRateDenylist#<init>","com.android.server.wm.HighRefreshRateDenylist#create"},tail);
            if(suffixMatches(frames,denylistSuffix)&&prefixMatches(frames,frames.length-denylistSuffix.length,configHead))return true;
            // WindowManagerConstants.start() (bytecode 13ae2c..13ae44, lines
            // 125-129) performs six read-only DeviceConfig lookups on the same
            // display thread. updateIgnoreActivityOrientationRequest reads twice.
            String[] wmcTail=concat(new String[]{"com.android.server.wm.WindowManagerConstants#start"},tail);
            String[][] wmcReads={
                {"android.provider.DeviceConfig#getLong","android.provider.DeviceConfigInterface$1#getLong","com.android.server.wm.WindowManagerConstants#updateSystemGestureExclusionLogDebounceMillis"},
                {"android.provider.DeviceConfig#getInt","android.provider.DeviceConfigInterface$1#getInt","com.android.server.wm.WindowManagerConstants#updateSystemGestureExclusionLimitDp"},
                {"android.provider.DeviceConfig#getBoolean","android.provider.DeviceConfigInterface$1#getBoolean","com.android.server.wm.WindowManagerConstants#updateSystemGestureExcludedByPreQStickyImmersive"},
                {"android.provider.DeviceConfig#getBoolean","android.provider.DeviceConfigInterface$1#getBoolean","com.android.server.wm.WindowManagerConstants#updateIgnoreActivityOrientationRequest"},
                {"android.provider.DeviceConfig#getProperty","android.provider.DeviceConfigInterface$1#getProperty","com.android.server.wm.WindowManagerConstants#updateIgnoreActivityOrientationRequest"},
                {"android.provider.DeviceConfig#getString","android.provider.DeviceConfigInterface$1#getString","com.android.server.wm.WindowManagerConstants#updateOptOutIgnoreActivityOrientationRequestList"}};
            for(String[] read:wmcReads){
                String[] suffix=concat(read,wmcTail);
                if(suffixMatches(frames,suffix)&&prefixMatches(frames,frames.length-suffix.length,configHead))return true;
            }
            return false;
        }
    }
    /** The real android.display ServiceThread raises a StrictMode thread-policy
     * violation, and the original StrictMode reporter forwards it through the
     * process-local AMS client to the original AMS, which asks DropBox whether
     * the system_server_strictmode tag is enabled. That is a single read-only
     * Settings.Global tag check. Only this exact observed stack is adapted, and
     * only on the actual DisplayThread; no write API, no tag added, no UID or
     * permission change. */
    static final class DisplayStrictModeDropBoxGate {
        static boolean permits(boolean actualDisplayThread,boolean selfPid,boolean selfUid,boolean owner,int uid,int queryUid,String method,String pkg,StackTraceElement[] frames){
            if(!actualDisplayThread||!selfPid||!selfUid||!owner||uid<=0||queryUid!=uid||!"checkPackage".equals(method)||!"android".equals(pkg)||frames==null)return false;
            String[] head={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow","com.android.providers.settings.SettingsProvider#enforceSettingReadable","com.android.providers.settings.SettingsProvider#getGlobalSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringForUser","android.provider.Settings$Global#getStringForUser","android.provider.Settings$Global#getString","com.android.server.DropBoxManagerService#isTagEnabled","com.android.server.DropBoxManagerService$2#isTagEnabled","android.os.DropBoxManager#isTagEnabled","com.android.server.am.ActivityManagerService#logStrictModeViolationToDropBox","com.android.server.am.ActivityManagerService#handleApplicationStrictModeViolation"};
            String[] tail={"android.os.Handler#handleCallback","android.os.Handler#dispatchMessage","android.os.Looper#loopOnce","android.os.Looper#loop","android.os.HandlerThread#run","com.android.server.ServiceThread#run"};
            int next=0;boolean strictReporter=false,blockGuard=false;
            for(StackTraceElement frame:frames){
                if(frame==null)return false;String c=frame.getClassName(),m=frame.getMethodName();
                // A write can never be adapted, even inside a read-shaped stack.
                if((c.equals("com.android.providers.settings.SettingsProvider")||c.equals("android.provider.Settings$Secure")||c.equals("android.provider.Settings$System")||c.equals("android.provider.Settings$Global")||c.equals("android.provider.Settings$Config")||c.equals("android.provider.DeviceConfig"))&&(m.startsWith("put")||m.startsWith("set")||m.startsWith("delete")||m.startsWith("reset")||m.startsWith("insert")||m.startsWith("update")||m.startsWith("mutate")))return false;
                if(next<head.length&&head[next].equals(c+"#"+m))next++;
                if(c.equals("android.os.StrictMode")&&m.equals("handleApplicationStrictModeViolation"))strictReporter=true;
                if(c.equals("android.os.StrictMode$AndroidBlockGuardPolicy")&&m.equals("onThreadPolicyViolation"))blockGuard=true;
            }
            if(next!=head.length||!strictReporter||!blockGuard)return false;
            // The observed stack ends in the real ServiceThread handler loop.
            if(frames.length<tail.length)return false;
            for(int i=0;i<tail.length;i++){
                StackTraceElement frame=frames[frames.length-tail.length+i];
                if(frame==null||!tail[i].equals(frame.getClassName()+"#"+frame.getMethodName()))return false;
            }
            return true;
        }
    }
    /** boot24: the real android.ui thread raises a StrictMode violation while
     * running a posted Runnable. The original DropBoxManagerService is not
     * started yet, so ActivityManagerService.logStrictModeViolationToDropBox
     * only asks whether the system_server_strictmode tag is enabled, which is a
     * read-only Settings.Global lookup. Observed stack (boot24, verbatim):
     *   AppOpsManager.checkPackage -> ContentProvider.getCallingAttributionSource
     *   -> getCallingPackage -> SettingsProvider.getCallingApplicationInfoOrThrow
     *   -> enforceSettingReadable -> getGlobalSetting -> call
     *   -> ContentProvider.call -> Transport.call
     *   -> NameValueCache.getStringForUser -> Global.getStringForUser
     *   -> Global.getString -> DropBoxManagerService.isTagEnabled
     *   -> DropBoxManagerService$2.isTagEnabled -> DropBoxManager.isTagEnabled
     *   -> AMS.logStrictModeViolationToDropBox
     *   -> AMS.handleApplicationStrictModeViolation
     *   -> reflective proxy client -> StrictMode.handleApplicationStrictModeViolation
     *   -> AndroidBlockGuardPolicy.onThreadPolicyViolation -> synthetic lambda
     *   -> Handler/Looper of the real UiThread.
     *
     * The provider side and the AMS/DropBox middle are matched as an ordered
     * subsequence because the reflective/proxy frames in between are generated
     * (their names are not part of the contract), while the reporter identity is
     * checked with explicit flags. Only this read is adapted, only on the actual
     * UiThread and with the process-owned AppOps transport. No write, no tag
     * insertion, no DropBox entry, no permission and no UID change. */
    static final class UiThreadStrictModeDropBoxGate {
        private static boolean isWrite(String c,String m){
            return (c.equals("com.android.providers.settings.SettingsProvider")||c.equals("android.provider.Settings$Secure")||c.equals("android.provider.Settings$System")||c.equals("android.provider.Settings$Global")||c.equals("android.provider.Settings$Config")||c.equals("android.provider.DeviceConfig"))&&(m.startsWith("put")||m.startsWith("insert")||m.startsWith("delete")||m.startsWith("set")||m.startsWith("write")||m.startsWith("update")||m.startsWith("reset")||m.startsWith("mutate"));
        }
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
            "android.provider.Settings$Global#getStringForUser",
            "android.provider.Settings$Global#getString",
            "com.android.server.DropBoxManagerService#isTagEnabled",
            "com.android.server.DropBoxManagerService$2#isTagEnabled",
            "android.os.DropBoxManager#isTagEnabled",
            "com.android.server.am.ActivityManagerService#logStrictModeViolationToDropBox",
            "com.android.server.am.ActivityManagerService#handleApplicationStrictModeViolation"};
        private static final String[] TAIL={
            "android.os.Handler#handleCallback",
            "android.os.Handler#dispatchMessage",
            "android.os.Looper#loopOnce",
            "android.os.Looper#loop",
            "android.os.HandlerThread#run",
            "com.android.server.ServiceThread#run",
            "com.android.server.UiThread#run"};
        static boolean permits(boolean actualUiThread,boolean selfPid,boolean selfUid,boolean owner,int uid,int queryUid,String method,String pkg,StackTraceElement[] frames){
            if(!actualUiThread||!selfPid||!selfUid||!owner||uid<=0||queryUid!=uid||!"checkPackage".equals(method)||!"android".equals(pkg)||frames==null)return false;
            if(frames.length<HEAD.length+TAIL.length)return false;
            // The observed stack must end in the real UiThread handler loop.
            int base=frames.length-TAIL.length;
            for(int i=0;i<TAIL.length;i++){
                StackTraceElement frame=frames[base+i];
                if(frame==null||isWrite(frame.getClassName(),frame.getMethodName()))return false;
                if(!TAIL[i].equals(frame.getClassName()+"#"+frame.getMethodName()))return false;
            }
            int next=0;boolean strictReporter=false,blockGuard=false;
            for(int i=0;i<base;i++){
                StackTraceElement frame=frames[i];
                if(frame==null)return false;
                String c=frame.getClassName(),m=frame.getMethodName();
                // A write can never be adapted, even inside a read-shaped stack.
                if(isWrite(c,m))return false;
                if(next<HEAD.length&&HEAD[next].equals(c+"#"+m))next++;
                if(c.equals("android.os.StrictMode")&&m.equals("handleApplicationStrictModeViolation"))strictReporter=true;
                if(c.equals("android.os.StrictMode$AndroidBlockGuardPolicy")&&m.equals("onThreadPolicyViolation"))blockGuard=true;
            }
            return next==HEAD.length&&strictReporter&&blockGuard;
        }
    }
    /** Original AMS StrictMode IO runnable: only its nested tag-enabled
     * Settings read is adapted. Actual addText/addData and DropBox persistence
     * continue through original services without fabricated success. */
    static final class DropBoxEntryReadGate {
        static boolean permits(boolean actualThread,boolean selfPid,boolean selfUid,boolean owner,int uid,int queryUid,String method,String pkg,StackTraceElement[] frames){
            if(!actualThread||!selfPid||!selfUid||!owner||uid<=0||queryUid!=uid||!"checkPackage".equals(method)||!"android".equals(pkg)||frames==null)return false;
            String[] required={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow","com.android.providers.settings.SettingsProvider#enforceSettingReadable","com.android.providers.settings.SettingsProvider#getGlobalSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringForUser","android.provider.Settings$Global#getStringForUser","android.provider.Settings$Global#getString","com.android.server.DropBoxManagerService#isTagEnabled","com.android.server.DropBoxManagerService#addEntry","com.android.server.DropBoxManagerService#addEntry","com.android.server.DropBoxManagerService#addData","com.android.server.DropBoxManagerService$2#addData","android.os.DropBoxManager#addData","android.os.DropBoxManager#addText","com.android.server.am.ActivityManagerService#$r8$lambda$lSR04XUWIQ2CQvSbjcn7B211q_k","com.android.server.am.ActivityManagerService$$ExternalSyntheticLambda7#run","android.os.Handler#handleCallback","android.os.Handler#dispatchMessage","android.os.Looper#loop","android.os.HandlerThread#run","com.android.server.ServiceThread#run"};
            String[] quota=required.clone();
            quota[12]="android.provider.Settings$Global#getInt";
            String[] quotaPath=new String[quota.length+1];
            System.arraycopy(quota,0,quotaPath,0,13);quotaPath[13]="com.android.server.DropBoxManagerService#trimToFit";
            System.arraycopy(quota,13,quotaPath,14,quota.length-13);
            int next=0,quotaNext=0;
            for(StackTraceElement frame:frames){
                if(frame==null)return false;String c=frame.getClassName(),m=frame.getMethodName();
                if(c.equals("com.android.providers.settings.SettingsProvider")&&(m.startsWith("put")||m.startsWith("set")||m.startsWith("mutate")||m.startsWith("insert")||m.startsWith("update")||m.startsWith("delete")||m.startsWith("reset")))return false;
                if(next<required.length&&required[next].equals(c+"#"+m))next++;
                if(quotaNext<quotaPath.length&&quotaPath[quotaNext].equals(c+"#"+m))quotaNext++;
            }
            return next==required.length||quotaNext==quotaPath.length;
        }
    }
    private static boolean isActualIoHandlerThread() throws Exception {
        Method get=Class.forName("com.android.server.IoThread").getDeclaredMethod("getHandler");get.setAccessible(true);
        Object handler=get.invoke(null);
        return handler instanceof android.os.Handler&&((android.os.Handler)handler).getLooper().getThread()==Thread.currentThread();
    }
    /** The real android.display ServiceThread, obtained from the original
     * DisplayThread singleton rather than from a thread name. */
    private static boolean isActualDisplayThread() throws Exception {
        Class<?> display=Class.forName("com.android.server.DisplayThread");
        Method get=null;
        for(Method candidate:display.getDeclaredMethods())if(candidate.getName().equals("get")&&candidate.getParameterCount()==0){get=candidate;break;}
        if(get==null)return false;
        get.setAccessible(true);Object thread=get.invoke(null);
        return thread instanceof Thread&&thread==Thread.currentThread();
    }
    /** The real android.ui ServiceThread via the original UiThread singleton. */
    private static boolean isActualUiThread() throws Exception {
        Class<?> ui=Class.forName("com.android.server.UiThread");
        Method get=ui.getMethod("getHandler");
        Object handler=get.invoke(null);
        return handler instanceof android.os.Handler&&((android.os.Handler)handler).getLooper().getThread()==Thread.currentThread();
    }
    /** The real com.android.internal.os.BackgroundThread handler, obtained from
     * the original singleton so a foreign thread cannot match. */
    private static boolean isActualBackgroundThread() throws Exception {
        Method get=Class.forName("com.android.internal.os.BackgroundThread").getDeclaredMethod("getHandler");
        get.setAccessible(true);
        Object handler=get.invoke(null);
        return handler instanceof android.os.Handler&&((android.os.Handler)handler).getLooper().getThread()==Thread.currentThread();
    }
    /** The original NetworkWatchlistService ServiceThread. Identified by the
     * original ServiceThread type and the name the original service assigns, so
     * a renamed or foreign thread cannot match. */
    private static boolean isActualWatchlistThread(){
        Thread current=Thread.currentThread();
        return current.getClass().getName().equals("com.android.server.ServiceThread")&&"NetworkWatchlistService".equals(current.getName());
    }
    /** The original InputMethodManagerService ServiceThread, identified by the
     * original ServiceThread type and the exact name the original service
     * assigns, so a renamed or foreign thread cannot match. */
    private static boolean isActualInputMethodThread(){
        Thread current=Thread.currentThread();
        return current.getClass().getName().equals("com.android.server.ServiceThread")&&"android.imms2".equals(current.getName());
    }
    private static boolean isActualAmsHandlerThread() throws Exception {
        Object local=Class.forName("com.android.server.LocalServices").getMethod("getService",Class.class).invoke(null,Class.forName("android.app.ActivityManagerInternal"));
        if(local==null||!local.getClass().getName().equals("com.android.server.am.ActivityManagerService$LocalService"))return false;
        Field field=local.getClass().getDeclaredField("this$0");field.setAccessible(true);Object ams=field.get(local);
        if(ams==null||!ams.getClass().getName().equals("com.android.server.am.ActivityManagerService"))return false;
        field=ams.getClass().getDeclaredField("mHandler");field.setAccessible(true);Object handler=field.get(ams);
        return handler instanceof android.os.Handler&&((android.os.Handler)handler).getLooper().getThread()==Thread.currentThread();
    }
    /** Original KeyGestureController behavior initialization only.
     * The real android.display ServiceThread runs that initializer, which
     * performs read-only Settings calls. Two exact original stacks have been
     * observed: Settings.Secure.getIntForUser (KeyGestureController.java:209)
     * and Settings.Global.getInt (:213). Both are core-readable, but the
     * provider attribution check still rejects the real App UID, so only those
     * two exact read stacks are adapted. No write API is ever adapted, no
     * setting is changed, no permission is granted and no UID is substituted;
     * every nonmatching call delegates to the original AppOps service. */
    static final class DisplayKeyGestureSecureReadGate {
        static boolean permits(boolean actualDisplayThread,boolean selfPid,boolean selfUid,boolean owner,int uid,int queryUid,String method,String pkg,StackTraceElement[] frames){
            if(!actualDisplayThread||!selfPid||!selfUid||!owner||uid<=0||queryUid!=uid||!"checkPackage".equals(method)||!"android".equals(pkg)||frames==null)return false;
            String[] head={"android.app.AppOpsManager#checkPackage","android.content.ContentProvider#getCallingAttributionSource","android.content.ContentProvider#getCallingPackage","com.android.providers.settings.SettingsProvider#getCallingApplicationInfoOrThrow","com.android.providers.settings.SettingsProvider#enforceSettingReadable"};
            String[] callPath={"com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#getStringForUser"};
            String[] tail={"com.android.server.input.KeyGestureController#initBehaviorsFromSettings","android.os.Handler#handleCallback","android.os.Handler#dispatchMessage","android.os.Looper#loopOnce","android.os.Looper#loop","android.os.HandlerThread#run","com.android.server.ServiceThread#run"};
            String[][] observed={
                {"com.android.providers.settings.SettingsProvider#getSecureSetting","android.provider.Settings$Secure#getStringForUser","android.provider.Settings$Secure#getIntForUser"},
                {"com.android.providers.settings.SettingsProvider#getGlobalSetting","android.provider.Settings$Global#getStringForUser","android.provider.Settings$Global#getString","android.provider.Settings$Global#getInt"}};
            for(String[] getters:observed){
                String[] required=new String[head.length+1+callPath.length+(getters.length-1)+tail.length];
                int at=0;
                System.arraycopy(head,0,required,at,head.length);at+=head.length;
                required[at++]=getters[0];                       // getSecure/getGlobalSetting
                System.arraycopy(callPath,0,required,at,callPath.length);at+=callPath.length;
                System.arraycopy(getters,1,required,at,getters.length-1);at+=getters.length-1;
                System.arraycopy(tail,0,required,at,tail.length);
                int next=0;
                for(StackTraceElement frame:frames){
                    if(frame==null)return false;String c=frame.getClassName(),m=frame.getMethodName();
                    // A write can never be adapted, even inside a read-shaped stack.
                    if((c.equals("com.android.providers.settings.SettingsProvider")||c.equals("android.provider.Settings$Secure")||c.equals("android.provider.Settings$System")||c.equals("android.provider.Settings$Global")||c.equals("android.provider.Settings$Config")||c.equals("android.provider.DeviceConfig"))&&(m.startsWith("put")||m.startsWith("set")||m.startsWith("delete")||m.startsWith("reset")||m.startsWith("insert")||m.startsWith("update")||m.startsWith("mutate")))return false;
                    if(next<required.length&&required[next].equals(c+"#"+m))next++;
                }
                if(next!=required.length)continue;
                // The observed original stack runs through the handler thread to
                // ServiceThread#run; require that bottom frame so a truncated or
                // deeper stack cannot match this exact read path.
                StackTraceElement last=frames[frames.length-1];
                if(last!=null&&required[required.length-1].equals(last.getClassName()+"#"+last.getMethodName()))return true;
            }
            return false;
        }
    }
    /** Original SettingsProvider handler's listener subscription only. No
     * restriction changes, permission grants, synthetic callbacks or UID edits. */
    /** Original SettingsProvider write precondition on the real SettingsProvider
     * handler thread. Bytecode of SettingsProvider.mutateGlobalSetting
     * (SettingsProvider.java:1552) is:
     *   enforceHasAtLeastOnePermission(WRITE_SECURE_SETTINGS)
     *   resolveCallingUserIdEnforcingPermissions(userId)
     *   Binder.getCallingUid()
     *   isSettingRestrictedForUser(key, userId, callingPackage, callingUid)
     *   if (restricted) return false;      // no write, no exception
     * The last call is UserManager.isSettingRestrictedForUser, which reaches
     * UserManagerService.isSettingRestrictedForUser (UserManagerService.java:
     * 3544). Bytecode of that method (services.jar 0x399820, 23 code units) is
     * only: getCallingUid(); if (uid != 1000) throw SecurityException
     * ("Non-system caller"); else return UserRestrictionsUtils
     * .isSettingRestrictedForUser(mContext, key, userId, callingPackage, uid).
     * The real semantic predicate is that static helper, which itself performs
     * no caller check: it matches the key against a fixed 48-key set and, when
     * a key matches, reads UserManager.hasUserRestriction. So on this exact
     * stack the original semantic result is obtainable without the UID wrapper.
     * Only this one exact observed stack is served by the original static
     * predicate; every other method, caller, thread and stack still delegates
     * to the original IUserManager binder, so the UID gate stays in force
     * everywhere else. No permission is granted, no UID is changed and no
     * setting value is invented. */
    static final class ProviderSettingRestrictionQueryGate {
        static boolean permits(boolean providerThread,boolean selfPid,boolean selfUid,boolean owner,String method,int count,StackTraceElement[] frames){
            if(!providerThread||!selfPid||!selfUid||!owner||!"isSettingRestrictedForUser".equals(method)||count!=4||frames==null)return false;
            String[] required={"android.os.UserManager#isSettingRestrictedForUser","com.android.providers.settings.SettingsProvider#isSettingRestrictedForUser","com.android.providers.settings.SettingsProvider#mutateGlobalSetting","com.android.providers.settings.SettingsProvider#insertGlobalSetting","com.android.providers.settings.SettingsProvider#call","android.content.ContentProvider#call","android.content.ContentProvider$Transport#call","android.provider.Settings$NameValueCache#putStringForUser","android.provider.Settings$Global#putStringForUser","android.provider.Settings$Global#putString"};
            int next=0;
            for(StackTraceElement frame:frames){
                if(frame==null)return false;
                String c=frame.getClassName(),m=frame.getMethodName();
                if(next<required.length&&required[next].equals(c+"#"+m))next++;
            }
            return next==required.length;
        }
    }

    static final class ProviderRestrictionsGate {
        static boolean permits(boolean providerThread,boolean selfPid,boolean selfUid,boolean owner,boolean listenerOwner,String method,int count,StackTraceElement[] frames){
            if(!providerThread||!selfPid||!selfUid||!owner||!listenerOwner||!"addUserRestrictionsListener".equals(method)||count!=1||frames==null)return false;
            boolean user=false,watch=false,lambda=false,callback=false,dispatch=false,loop=false,thread=false;
            for(StackTraceElement frame:frames){String c=frame.getClassName(),m=frame.getMethodName();
                if(c.equals("android.os.UserManager")&&m.equals("addUserRestrictionsListener"))user=true;
                if(c.equals("com.android.providers.settings.SettingsProvider")){if(m.equals("startWatchingUserRestrictionChanges"))watch=true;if(m.equals("lambda$onCreate$0"))lambda=true;}
                if(c.equals("android.os.Handler")){if(m.equals("handleCallback"))callback=true;if(m.equals("dispatchMessage"))dispatch=true;}
                if(c.equals("android.os.Looper")&&m.equals("loop"))loop=true;
                if(c.equals("android.os.HandlerThread")&&m.equals("run"))thread=true;
                if((c.equals("android.os.UserManager")||c.equals("com.android.server.pm.UserManagerService"))&&(m.startsWith("set")||m.startsWith("create")||m.startsWith("remove")||m.startsWith("grant")))return false;
            }
            return user&&watch&&lambda&&callback&&dispatch&&loop&&thread;
        }
    }
    private static void installCoreAttributionCheckPackageAdapter(Object provider,Thread systemServerMain,int pid,int uid) throws Exception {
        requirePrivateBinderTransport("core_attribution_prepare");
        Class<?> contentProvider=Class.forName("android.content.ContentProvider");Field transportField=contentProvider.getDeclaredField("mTransport");transportField.setAccessible(true);
        Object transport=transportField.get(provider);if(transport==null||!transport.getClass().getName().equals("android.content.ContentProvider$Transport"))throw new IOException("Original SettingsProvider transport unavailable");
        Field appOpsField=transport.getClass().getDeclaredField("mAppOpsManager");appOpsField.setAccessible(true);Object appOps=appOpsField.get(transport);
        if(appOps==null||appOps.getClass()!=Class.forName("android.app.AppOpsManager"))throw new IOException("Original SettingsProvider AppOpsManager unavailable");
        Class<?> api=Class.forName("com.android.internal.app.IAppOpsService");Field serviceField=appOps.getClass().getDeclaredField("mService");serviceField.setAccessible(true);
        final Object original=serviceField.get(appOps);final Method lookup=Class.forName("android.os.ServiceManager").getDeclaredMethod("checkService",String.class);
        final IBinder binder=(IBinder)lookup.invoke(null,"appops");
        if(original==null||binder==null||original!=binder||!api.isInstance(original)||!binder.getClass().getName().equals("com.android.server.appop.AppOpsService"))throw new IOException("Original AppOps owner identity unavailable");
        Method check=api.getMethod("checkPackage",int.class,String.class);int originalResult;
        try{originalResult=(Integer)check.invoke(original,uid,"android");}
        catch(InvocationTargetException error){throw new IOException("Original AppOps package check failed unexpectedly",error.getCause());}
        if(originalResult==0)throw new IOException("Core package already maps to App UID; refuse unnecessary compatibility adapter");
        final java.util.concurrent.atomic.AtomicInteger adaptedReads=new java.util.concurrent.atomic.AtomicInteger();
        final Field actualAppOpsField=appOpsField;
        Object adapter=Proxy.newProxyInstance(api.getClassLoader(),new Class<?>[]{api},(proxy,method,args)->{
            if(method.getName().equals("toString"))return "KealVMOriginalCoreAttributionCheckPackageClient";
            if(method.getName().equals("hashCode"))return System.identityHashCode(proxy);
            if(method.getName().equals("equals"))return proxy==args[0];
            try{
                int queryUid=args!=null&&args.length==2&&args[0] instanceof Integer?(Integer)args[0]:-1;
                String packageName=args!=null&&args.length==2&&args[1] instanceof String?(String)args[1]:null;
                // Observe BEFORE owner lookup: a dead socket must not cause
                // another BinderProxy transaction from an error-reporting path.
                if(nativePrivateBinderStatus()!=0){
                    System.err.println("KealVM_CORE_ATTRIBUTION_DISPATCH_REFUSED private_transport_unhealthy=yes owner_lookup_not_attempted=yes adapter_not_replaced=yes original_local_AppOps_delegated=yes");System.err.flush();
                    return method.invoke(original,args);
                }
                boolean currentOwner=transportField.get(provider)==transport&&actualAppOpsField.get(transport)==appOps&&serviceField.get(appOps)==proxy&&lookup.invoke(null,"appops")==binder;
                boolean selfPid=Binder.getCallingPid()==pid,selfUid=Binder.getCallingUid()==uid;
                StackTraceElement[] frames=Thread.currentThread().getStackTrace();
                boolean exactProvider=provider.getClass().getName().equals("com.android.providers.settings.SettingsProvider");
                boolean originalRead=CoreAttributionCheckPackageGate.permits(Thread.currentThread()==systemServerMain,selfPid,selfUid,exactProvider,currentOwner,uid,queryUid,method.getName(),packageName,frames);
                boolean dropBoxRead=false;String scope="provider_initialization";
                if(!originalRead&&selfPid&&selfUid&&currentOwner&&queryUid==uid&&"checkPackage".equals(method.getName())&&"android".equals(packageName)){
                    dropBoxRead=DevicePolicyOwnersConfigReadGate.permits(Thread.currentThread()==systemServerMain,selfPid,selfUid,exactProvider,currentOwner,uid,queryUid,method.getName(),packageName,frames);
                    if(dropBoxRead)scope="original_DPM_Owners_load_DeviceConfig_getBoolean_read";
                    if(!dropBoxRead){dropBoxRead=SystemServerContentCaptureConfigReadGate.permits(Thread.currentThread()==systemServerMain,selfPid,selfUid,exactProvider,currentOwner,uid,queryUid,method.getName(),packageName,frames);if(dropBoxRead)scope="original_SystemServer_startContentCaptureService_DeviceConfig_read";}
                    if(!dropBoxRead){dropBoxRead=UiModeInitPoolSecureReadGate.permits(true,selfPid,selfUid,exactProvider,currentOwner,uid,queryUid,method.getName(),packageName,frames);if(dropBoxRead)scope="original_UiModeManagerService_onStart_secure_read";}
                    if(!dropBoxRead){dropBoxRead=WatchdogDropBoxReadGate.permits(Thread.currentThread().getName().equals("watchdogWriteToDropbox"),selfPid,selfUid,exactProvider,currentOwner,uid,queryUid,method.getName(),packageName,frames);if(dropBoxRead)scope="original_Watchdog_DropBox_isTagEnabled_read";}
                    if(!dropBoxRead){dropBoxRead=DropBoxAttributionGate.permits(isActualAmsHandlerThread(),selfPid,selfUid,currentOwner,uid,queryUid,method.getName(),packageName,frames);if(dropBoxRead)scope="original_AMS_DropBox_isTagEnabled";}
                    if(!dropBoxRead&&DropBoxEntryReadGate.permits(true,selfPid,selfUid,currentOwner,uid,queryUid,method.getName(),packageName,frames)){dropBoxRead=isActualIoHandlerThread();if(dropBoxRead)scope="original_AMS_DropBox_addEntry";}
                    if(!dropBoxRead){dropBoxRead=InputMethodSecureReadGate.permits(isActualInputMethodThread(),selfPid,selfUid,currentOwner,uid,queryUid,method.getName(),packageName,frames);if(dropBoxRead)scope="original_InputMethodManagerService_initializeUsers_secure_read";}
                    if(!dropBoxRead){dropBoxRead=StorageStatsGlobalReadGate.permits(isActualIoHandlerThread(),selfPid,selfUid,currentOwner,uid,queryUid,method.getName(),packageName,frames);if(dropBoxRead)scope="original_StorageStatsService_isCacheQuotaCalculationsEnabled_global_read";}
                    if(!dropBoxRead&&Thread.currentThread().getClass().getName().equals("com.android.server.ServiceThread")){dropBoxRead=StrictModeAnyThreadDropBoxGate.permits(true,selfPid,selfUid,currentOwner,uid,queryUid,method.getName(),packageName,frames);if(dropBoxRead)scope="original_StrictMode_DropBox_isTagEnabled_on_service_thread";}
                    if(!dropBoxRead){dropBoxRead=DisplayStrictModeDropBoxGate.permits(isActualDisplayThread(),selfPid,selfUid,currentOwner,uid,queryUid,method.getName(),packageName,frames);if(dropBoxRead)scope="original_StrictMode_DropBox_isTagEnabled_on_display_thread";}
                    if(!dropBoxRead){dropBoxRead=UiThreadStrictModeDropBoxGate.permits(isActualUiThread(),selfPid,selfUid,currentOwner,uid,queryUid,method.getName(),packageName,frames);if(dropBoxRead)scope="original_StrictMode_DropBox_isTagEnabled_on_ui_thread";}
                    if(!dropBoxRead){dropBoxRead=WindowManagerServiceSettingsReadGate.permits(isActualDisplayThread(),selfPid,selfUid,currentOwner,uid,queryUid,method.getName(),packageName,frames);if(dropBoxRead)scope="original_WindowManagerService_constructor_settings_read";}
                    if(!dropBoxRead){dropBoxRead=DisplayKeyGestureSecureReadGate.permits(isActualDisplayThread(),selfPid,selfUid,currentOwner,uid,queryUid,method.getName(),packageName,frames);if(dropBoxRead)scope="original_KeyGestureController_settings_read";}
                    if(!dropBoxRead){dropBoxRead=DisplayPolicySecureReadGate.permits(Thread.currentThread()==systemServerMain,selfPid,selfUid,currentOwner,uid,queryUid,method.getName(),packageName,frames);if(dropBoxRead)scope="original_DisplayPolicy_force_show_nav_bar_secure_read";}
                    if(!dropBoxRead){dropBoxRead=DisplayPolicySecureReadGate.permitsRotation(Thread.currentThread()==systemServerMain,selfPid,selfUid,currentOwner,uid,queryUid,method.getName(),packageName,frames);if(dropBoxRead)scope="original_DisplayRotation_updateSettings_read";}
                    if(!dropBoxRead){dropBoxRead=DisplayPolicySecureReadGate.permitsDisplayPolicyConfiguration(Thread.currentThread()==systemServerMain,selfPid,selfUid,currentOwner,uid,queryUid,method.getName(),packageName,frames);if(dropBoxRead)scope="original_DisplayPolicy_onConfigurationChanged_gesture_inset_read";}
                    if(!dropBoxRead){dropBoxRead=TaskIntentSecureReadGate.permits(Thread.currentThread()==systemServerMain,selfPid,selfUid,currentOwner,uid,queryUid,method.getName(),packageName,frames);if(dropBoxRead)scope="original_Task_setIntent_user_setup_complete_read";}
                    if(!dropBoxRead){dropBoxRead=UiThreadAccessibilitySetupSecureReadGate.permits(isActualUiThread(),selfPid,selfUid,currentOwner,uid,queryUid,method.getName(),packageName,frames);if(dropBoxRead)scope="original_AccessibilityShortcutController_user_setup_complete_read";}
                    if(!dropBoxRead){dropBoxRead=PhoneWindowManagerSettingsReadGate.permits(isActualUiThread(),selfPid,selfUid,currentOwner,uid,queryUid,method.getName(),packageName,frames);if(dropBoxRead)scope="original_PhoneWindowManager_updateSettings_read";}
                    if(!dropBoxRead){dropBoxRead=BluetoothSettingsReadGate.permits(Thread.currentThread()==systemServerMain,selfPid,selfUid,currentOwner,uid,queryUid,method.getName(),packageName,frames);if(dropBoxRead)scope="original_BluetoothManagerService_loadStoredNameAndAddress_secure_read";}
                    if(!dropBoxRead){dropBoxRead=WatchlistReportReadGate.permits(isActualWatchlistThread(),selfPid,selfUid,currentOwner,uid,queryUid,method.getName(),packageName,frames);if(dropBoxRead)scope="original_WatchlistLoggingHandler_shouldReportNetworkWatchlist_read";}
                    if(!dropBoxRead){dropBoxRead=PinnerConfigReadGate.permits(isActualBackgroundThread(),selfPid,selfUid,currentOwner,uid,queryUid,method.getName(),packageName,frames);if(dropBoxRead)scope="original_PinnerService_refreshPinAnonConfig_deviceconfig_read";}
                    if(!dropBoxRead){dropBoxRead=ProfcollectConfigReadGate.permits(Thread.currentThread()==systemServerMain,selfPid,selfUid,currentOwner,uid,queryUid,method.getName(),packageName,frames);if(dropBoxRead)scope="original_ProfcollectForwardingService_enabled_deviceconfig_read";}
                    if(!dropBoxRead){dropBoxRead=WatchlistGlobalWritePackageGate.permits(isActualWatchlistThread(),selfPid,selfUid,currentOwner,uid,queryUid,method.getName(),packageName,frames);if(dropBoxRead)scope="original_WatchlistLoggingHandler_putLong_calling_package";}
                }
                if(originalRead||dropBoxRead){
                    int count=adaptedReads.incrementAndGet();
                    System.err.println("KealVM_CORE_ATTRIBUTION_PACKAGE_CHECK_ADAPTED package=android caller_uid="+uid+" actual_core_manifest_uid="+uid+" original_AppOps_result="+originalResult+" exact_original_self_read=yes scope="+scope+" read_count="+count+" original_AppOps_service_registered=yes package_database_mutated=no permission_grant=no UID_override=no");System.err.flush();return 0;
                }
                return method.invoke(original,args);
            }catch(InvocationTargetException error){throw error.getCause();}
        });
        if(serviceField.get(appOps)!=original||lookup.invoke(null,"appops")!=binder)throw new IOException("Original AppOps owner changed before local client installation");
        requirePrivateBinderTransport("core_attribution_commit");
        serviceField.set(appOps,adapter);
        if(serviceField.get(appOps)!=adapter||lookup.invoke(null,"appops")!=binder)throw new IOException("SettingsProvider-local AppOps client attachment failed");
        System.err.println("KealVM_CORE_ATTRIBUTION_CLIENT_INSTALLED exact_SettingsProvider_transport=yes original_AppOps_service_registration_unchanged=yes baseline_core_package_check=denied app_uid="+uid+" only_explicit_original_provider_initialization_self_reads_adapted=yes all_other_calls_delegate=yes package_database_mutated=no permission_grant=no UID_override=no");System.err.flush();
    }
    private static final java.util.concurrent.atomic.AtomicBoolean restrictionsPreparation=new java.util.concurrent.atomic.AtomicBoolean();
    private static void prepareProviderRestrictionsClient(Thread systemServerMain) throws Exception {
        requirePrivateBinderTransport("provider_restrictions_schedule");
        if(!restrictionsPreparation.compareAndSet(false,true))return;
        android.os.HandlerThread found=null;
        for(Thread candidate:Thread.getAllStackTraces().keySet())if(candidate instanceof android.os.HandlerThread&&candidate.getName().equals("SettingsProvider")){
            if(found!=null)throw new IOException("Ambiguous original SettingsProvider handler");found=(android.os.HandlerThread)candidate;
        }
        if(found==null)throw new IOException("Original provider handler not started");
        final android.os.HandlerThread originalThread=found;
        // This bounded preparation task is enqueued before original onCreate
        // posts its watcher. Main is never blocked and no ready state is set.
        boolean queued=new android.os.Handler(originalThread.getLooper()).postAtFrontOfQueue(()->{
            try{
                Object current=Class.forName("android.app.ActivityThread").getMethod("currentActivityThread").invoke(null);
                Field mapField=current.getClass().getDeclaredField("mProviderMap");mapField.setAccessible(true);Object map=mapField.get(current);
                if(!(map instanceof Map))throw new IOException("Original provider map type changed");
                Object provider=null;long deadline=System.nanoTime()+20000000000L;
                while(provider==null&&System.nanoTime()<deadline){
                    synchronized(map){for(Object record:((Map<?,?>)map).values()){
                        Field value=record.getClass().getDeclaredField("mLocalProvider");value.setAccessible(true);Object local=value.get(record);
                        if(local!=null&&local.getClass().getName().equals("com.android.providers.settings.SettingsProvider")){
                            if(provider!=null&&provider!=local)throw new IOException("Ambiguous original provider instance");provider=local;
                        }
                    }}
                    if(provider==null)Thread.sleep(10);
                }
                if(provider==null)throw new IOException("Original SettingsProvider did not publish; no callback skipped");
                final Object originalProvider=provider;
                Field thread=provider.getClass().getDeclaredField("mHandlerThread");thread.setAccessible(true);
                if(thread.get(provider)!=originalThread||Thread.currentThread()!=originalThread)throw new IOException("Original provider handler owner mismatch");
                android.content.Context context=((android.content.ContentProvider)provider).getContext();
                File root=new File(System.getenv("KEAL_VM_GUEST_ROOT")).getCanonicalFile();
                if(!new File(context.getApplicationInfo().sourceDir).getCanonicalFile().equals(new File(root,"system/priv-app/SettingsProvider/SettingsProvider.apk")))throw new IOException("Unexpected original provider APK source");
                installCoreAttributionCheckPackageAdapter(provider,systemServerMain,android.os.Process.myPid(),android.os.Process.myUid());
                Field managerField=provider.getClass().getDeclaredField("mUserManager");managerField.setAccessible(true);Object manager=managerField.get(provider);
                Class<?> userManager=Class.forName("android.os.UserManager"),api=Class.forName("android.os.IUserManager"),callbackApi=Class.forName("android.os.IUserRestrictionsListener");
                if(manager==null||manager.getClass()!=userManager)throw new IOException("Unexpected provider UserManager");
                Field service=userManager.getDeclaredField("mService");service.setAccessible(true);final Object original=service.get(manager);
                final Method lookup=Class.forName("android.os.ServiceManager").getMethod("checkService",String.class);
                requirePrivateBinderTransport("provider_restrictions_owner_lookup");
                final IBinder binder=(IBinder)lookup.invoke(null,"user");
                if(original!=binder||binder==null||!binder.getClass().getName().equals("com.android.server.pm.UserManagerService"))throw new IOException("Original UMS binder mismatch");
                Class<?> internal=Class.forName("com.android.server.pm.UserManagerInternal"),localListener=Class.forName("com.android.server.pm.UserManagerInternal$UserRestrictionsListener");
                final Object local=Class.forName("com.android.server.LocalServices").getMethod("getService",Class.class).invoke(null,internal);
                if(local==null||!local.getClass().getName().equals("com.android.server.pm.UserManagerService$LocalService"))throw new IOException("Original UMS local API unavailable");
                final Field enclosing=local.getClass().getDeclaredField("this$0");enclosing.setAccessible(true);
                if(enclosing.get(local)!=original)throw new IOException("UMS local/Binder owner mismatch");
                final Method register=internal.getMethod("addUserRestrictionsListener",localListener);register.setAccessible(true);
                final java.lang.reflect.Constructor<?> bridge=Class.forName("com.android.server.pm.UserManagerService$$ExternalSyntheticLambda7").getDeclaredConstructor(callbackApi);bridge.setAccessible(true);
                final Field listeners=original.getClass().getDeclaredField("mUserRestrictionsListeners");listeners.setAccessible(true);
                final int pid=android.os.Process.myPid(),uid=android.os.Process.myUid();
                final java.util.concurrent.atomic.AtomicBoolean subscribed=new java.util.concurrent.atomic.AtomicBoolean();
                Object adapter=Proxy.newProxyInstance(api.getClassLoader(),new Class<?>[]{api},(proxy,method,args)->{
                    if(method.getName().equals("toString"))return "KealVMOriginalProviderRestrictionsLocalClient";
                    if(method.getName().equals("hashCode"))return System.identityHashCode(proxy);
                    if(method.getName().equals("equals"))return proxy==args[0];
                    try{
                        Object callback=args!=null&&args.length==1?args[0]:null;boolean callbackOwner=false;
                        if(callback!=null&&callback.getClass().getName().equals("com.android.providers.settings.SettingsProvider$3")){
                            Field callbackParent=callback.getClass().getDeclaredField("this$0");callbackParent.setAccessible(true);callbackOwner=callbackParent.get(callback)==originalProvider;
                        }
                        requirePrivateBinderTransport("provider_restrictions_dispatch");
                        boolean actualOwner=lookup.invoke(null,"user")==binder&&enclosing.get(local)==original;
                        // Original SettingsProvider write precondition, served by the
                        // original static predicate that the UID wrapper delegates to.
                        if(ProviderSettingRestrictionQueryGate.permits(Thread.currentThread()==originalThread||isActualWatchlistThread(),Binder.getCallingPid()==pid,Binder.getCallingUid()==uid,actualOwner,method.getName(),args==null?0:args.length,Thread.currentThread().getStackTrace())){
                            Object result=Class.forName("com.android.server.pm.UserRestrictionsUtils")
                                .getMethod("isSettingRestrictedForUser",android.content.Context.class,String.class,int.class,String.class,int.class)
                                .invoke(null,((android.content.ContentProvider)originalProvider).getContext(),(String)args[0],((Integer)args[1]),(String)args[2],((Integer)args[3]));
                            System.err.println("KealVM_PROVIDER_SETTING_RESTRICTION_QUERY key="+args[0]+" user="+args[1]+" calling_package="+args[2]+" calling_uid="+args[3]+" original_static_predicate_result="+result+" scope=original_UserRestrictionsUtils_isSettingRestrictedForUser uid_gate_not_bypassed_elsewhere=yes permission_grant=no UID_override=no value_invented=no");System.err.flush();
                            return result;
                        }
                        // Original post-write running-user enumeration, served by the
                        // original UserManagerInternal API that skips only the
                        // caller-identity gate and performs the same getUsersInternal.
                        if(ProviderRunningUsersQueryGate.permits(Thread.currentThread()==originalThread||isActualWatchlistThread(),Binder.getCallingPid()==pid,Binder.getCallingUid()==uid,actualOwner,method.getName(),args==null?0:args.length,Thread.currentThread().getStackTrace())){
                            Object runningUsersInternal=Class.forName("com.android.server.LocalServices").getMethod("getService",Class.class).invoke(null,Class.forName("com.android.server.pm.UserManagerInternal"));
                            if(runningUsersInternal==null)throw new IOException("Original UserManagerInternal unavailable");
                            Object users=runningUsersInternal.getClass().getMethod("getUsers",boolean.class).invoke(runningUsersInternal,((Boolean)args[0]));
                            System.err.println("KealVM_PROVIDER_RUNNING_USERS_QUERY include_disabled="+args[0]+" include_hidden="+args[1]+" include_system="+args[2]+" users="+(users instanceof java.util.List?((java.util.List<?>)users).size():-1)+" scope=original_UserManagerInternal_getUsers uid_gate_not_bypassed_elsewhere=yes user_created=no user_modified=no permission_grant=no UID_override=no");System.err.flush();
                            return users;
                        }
                        if(DevicePolicyWifiUsersQueryGate.permits(Thread.currentThread()==systemServerMain,Binder.getCallingPid()==pid,Binder.getCallingUid()==uid,actualOwner,method.getName(),args,Thread.currentThread().getStackTrace())){
                            Object userInternal=Class.forName("com.android.server.LocalServices").getMethod("getService",Class.class).invoke(null,Class.forName("com.android.server.pm.UserManagerInternal"));
                            if(userInternal==null)throw new IOException("Original UserManagerInternal unavailable for WiFi NIAP read");
                            Object users=userInternal.getClass().getMethod("getUsers",boolean.class,boolean.class,boolean.class).invoke(userInternal,args[0],args[1],args[2]);
                            if(!(users instanceof java.util.List))throw new IOException("Original UserManagerInternal returned invalid user list");
                            System.err.println("KealVM_WIFI_DPM_PROFILE_OWNER_USERS_QUERY original_UserManagerInternal_getUsers=yes original_flags="+Arrays.toString(args)+" real_users="+((java.util.List<?>)users).size()+" exact_stack=WifiInjector_FrameworkFacade_DPM_NIAP_profile_owner_read user_created=no user_modified=no permission_grant=no UID_override=no");System.err.flush();return users;
                        }
                        if(DevicePolicyOwnersAliveUsersGate.permits(Thread.currentThread()==systemServerMain,Binder.getCallingPid()==pid,Binder.getCallingUid()==uid,actualOwner,method.getName(),args,Thread.currentThread().getStackTrace())){
                            Object ownersUsersInternal=Class.forName("com.android.server.LocalServices").getMethod("getService",Class.class).invoke(null,Class.forName("com.android.server.pm.UserManagerInternal"));
                            if(ownersUsersInternal==null)throw new IOException("Original UserManagerInternal unavailable");
                            Object ownersUsers=ownersUsersInternal.getClass().getMethod("getUsers",boolean.class).invoke(ownersUsersInternal,Boolean.TRUE);
                            System.err.println("KealVM_DEVICEPOLICY_OWNERS_ALIVE_USERS_QUERY include_disabled=true include_hidden=true include_system=true users="+(ownersUsers instanceof java.util.List?((java.util.List<?>)ownersUsers).size():-1)+" exact_stack=Owners.load_DPM.loadOwners_DPM.constructor_Lifecycle.constructor original_UserManagerInternal_getUsers=yes uid_gate_not_bypassed_elsewhere=yes user_created=no user_modified=no permission_grant=no UID_override=no");System.err.flush();
                            return ownersUsers;
                        }
                        if(DevicePolicyUpgradeUsersQueryGate.permits(Thread.currentThread()==originalThread||Thread.currentThread()==systemServerMain,Binder.getCallingPid()==pid,Binder.getCallingUid()==uid,actualOwner,method.getName(),args==null?0:args.length,Thread.currentThread().getStackTrace())){
                            Object dpmUsersInternal=Class.forName("com.android.server.LocalServices").getMethod("getService",Class.class).invoke(null,Class.forName("com.android.server.pm.UserManagerInternal"));
                            if(dpmUsersInternal==null)throw new IOException("Original UserManagerInternal unavailable");
                            Object dpmUsers=dpmUsersInternal.getClass().getMethod("getUsers",boolean.class).invoke(dpmUsersInternal,((Boolean)args[0]));
                            System.err.println("KealVM_DEVICEPOLICY_USERS_QUERY include_disabled="+args[0]+" include_hidden="+args[1]+" include_system="+args[2]+" users="+(dpmUsers instanceof java.util.List?((java.util.List<?>)dpmUsers).size():-1)+" scope=original_UserManagerInternal_getUsers_dpm_upgrade uid_gate_not_bypassed_elsewhere=yes user_created=no user_modified=no permission_grant=no UID_override=no");System.err.flush();
                            return dpmUsers;
                        }
                        if(ProviderRestrictionsGate.permits(Thread.currentThread()==originalThread,Binder.getCallingPid()==pid,Binder.getCallingUid()==uid,actualOwner,callbackOwner,method.getName(),args==null?0:args.length,Thread.currentThread().getStackTrace())){
                            if(!subscribed.compareAndSet(false,true))throw new IOException("Refuse duplicate provider listener subscription");
                            try{method.invoke(original,args);throw new IOException("Original system-only listener unexpectedly allowed UID "+uid);}
                            catch(InvocationTargetException expected){if(!(expected.getCause() instanceof SecurityException))throw expected;}
                            java.util.concurrent.atomic.AtomicReference<Throwable> negative=new java.util.concurrent.atomic.AtomicReference<>();
                            Thread outsider=new Thread(()->{try{method.invoke(proxy,args);negative.set(new IOException("Nonmatching listener client unexpectedly allowed"));}catch(InvocationTargetException expected){if(!(expected.getCause() instanceof SecurityException))negative.set(expected.getCause());}catch(Throwable error){negative.set(error);}},"keal_vm-provider-listener-negative");
                            outsider.setDaemon(true);outsider.start();outsider.join(2000);
                            if(outsider.isAlive()||negative.get()!=null)throw new IOException("Original nonmatching listener denial not verified",negative.get());
                            Object exactOriginalBridge=bridge.newInstance(callback);
                            register.invoke(local,exactOriginalBridge);
                            Object originalList=listeners.get(original);boolean present;
                            synchronized(originalList){present=((java.util.List<?>)originalList).contains(exactOriginalBridge);}
                            if(!present)throw new IOException("Original listener list missing completed subscription");
                            System.err.println("KealVM_PROVIDER_RESTRICTIONS_SUBSCRIBED original_public_direct=SecurityException nonmatching_local_client=SecurityException original_local_API=UserManagerInternal.addUserRestrictionsListener original_UMS_bridge=yes original_listener_list_contains_bridge=yes actual_UID="+uid+" guest_UID_unchanged=yes restriction_values_unchanged=yes synthetic_callbacks=no registered_service_unchanged=yes");System.err.flush();return null;
                        }
                        return method.invoke(original,args);
                    }catch(InvocationTargetException error){throw error.getCause();}
                });
                requirePrivateBinderTransport("provider_restrictions_commit");
                if(service.get(manager)!=original)throw new IOException("Provider UserManager client changed before commit");
                service.set(manager,adapter);
                if(service.get(manager)!=adapter||lookup.invoke(null,"user")!=binder)throw new IOException("Provider-local client attachment failed");
                // DPM creates an attribution Context before obtaining UserManager:
                // ContextImpl.createAttributionContext() creates a distinct ContextImpl
                // with its own mServiceCache. Wrap only the existing "user" fetcher so
                // its normal per-context caching remains intact, then attach this exact
                // adapter to each UserManager the original fetcher returns.
                Class<?> registry=Class.forName("android.app.SystemServiceRegistry");
                Field fetchersField=registry.getDeclaredField("SYSTEM_SERVICE_FETCHERS");fetchersField.setAccessible(true);
                Object fetchersObject=fetchersField.get(null);
                if(!(fetchersObject instanceof Map))throw new IOException("SystemServiceRegistry fetcher map unavailable");
                @SuppressWarnings("unchecked") final Map<Object,Object> fetchers=(Map<Object,Object>)fetchersObject;
                final Object originalFetcher=fetchers.get("user");
                final Class<?> fetcherApi=Class.forName("android.app.SystemServiceRegistry$ServiceFetcher");
                if(originalFetcher==null||!fetcherApi.isInstance(originalFetcher))throw new IOException("Original user ServiceFetcher unavailable");
                Object wrappedFetcher=Proxy.newProxyInstance(fetcherApi.getClassLoader(),new Class<?>[]{fetcherApi},(fetcherProxy,fetcherMethod,fetcherArgs)->{
                    if(fetcherMethod.getDeclaringClass()==Object.class){
                        if(fetcherMethod.getName().equals("toString"))return "KealVMUserServiceFetcherAdapter";
                        if(fetcherMethod.getName().equals("hashCode"))return System.identityHashCode(fetcherProxy);
                        if(fetcherMethod.getName().equals("equals"))return fetcherProxy==fetcherArgs[0];
                    }
                    try{
                        Object fetched=fetcherMethod.invoke(originalFetcher,fetcherArgs);
                        if(fetcherMethod.getName().equals("getService")&&fetched!=null){
                            if(!userManager.isInstance(fetched))throw new IOException("Original user fetcher returned unexpected class "+fetched.getClass().getName());
                            Object currentService=service.get(fetched);
                            if(currentService!=adapter){
                                if(currentService!=original)throw new IOException("UserManager service changed before adapter attachment");
                                service.set(fetched,adapter);
                            }
                            if(service.get(fetched)!=adapter)throw new IOException("Attribution-context UserManager adapter attachment failed");
                            Object contextArg=fetcherArgs!=null&&fetcherArgs.length==1?fetcherArgs[0]:null;
                            String attribution="unknown";
                            try{if(contextArg instanceof android.content.Context)attribution=String.valueOf(((android.content.Context)contextArg).getAttributionTag());}catch(Throwable ignored){}
                            if("DevicePolicyManagerService".equals(attribution)){
                                System.err.println("KealVM_PROVIDER_RESTRICTIONS_ATTRIBUTED_CLIENT_INSTALLED attribution=DevicePolicyManagerService context_class="+(contextArg==null?"null":contextArg.getClass().getName())+" um_identity="+System.identityHashCode(fetched)+" service_is_adapter="+(service.get(fetched)==adapter)+" all_nonmatching_calls_delegate=yes no_permission_grant=yes");System.err.flush();
                            }
                        }
                        return fetched;
                    }catch(InvocationTargetException error){throw error.getCause();}
                });
                synchronized(fetchers){
                    if(fetchers.get("user")!=originalFetcher)throw new IOException("User ServiceFetcher changed before commit");
                    fetchers.put("user",wrappedFetcher);
                    if(fetchers.get("user")!=wrappedFetcher)throw new IOException("User ServiceFetcher adapter commit failed");
                }
                System.err.println("KealVM_PROVIDER_RESTRICTIONS_FETCHER_INSTALLED exact_user_fetcher=yes original_fetcher_preserved=yes per_context_cache_preserved=yes attribution_contexts_covered=yes service_registry_map_only_user_changed=yes no_permission_grant=yes");System.err.flush();
                System.err.println("KealVM_PROVIDER_RESTRICTIONS_CLIENT_INSTALLED exact_provider_instance=yes original_handler_thread=yes all_nonmatching_calls_delegate=yes no_permission_grant=yes no_ready_claim=yes");System.err.flush();
                // Also repair already-cached system contexts created before the
                // fetcher wrapper was installed. New attribution contexts are covered
                // by the wrapper above; an existing adapter is accepted as-is.
                try{
                    Class<?> activityThreadClass=Class.forName("android.app.ActivityThread");
                    Object activityThread=activityThreadClass.getMethod("currentActivityThread").invoke(null);
                    Object systemContext=activityThreadClass.getMethod("getSystemContext").invoke(activityThread);
                    Field clientService=userManager.getDeclaredField("mService");clientService.setAccessible(true);
                    Object systemUserManager=systemContext==null?null:((android.content.Context)systemContext).getSystemService("user");
                    if(systemUserManager!=null&&userManager.isInstance(systemUserManager)&&systemUserManager!=manager){
                        Object currentService=clientService.get(systemUserManager);
                        if(currentService==original)clientService.set(systemUserManager,adapter);
                        else if(currentService!=adapter)throw new IOException("System context UserManager service changed unexpectedly");
                        System.err.println("KealVM_PROVIDER_RESTRICTIONS_SYSTEM_CLIENT_INSTALLED system_context_instance=yes service_is_adapter="+(clientService.get(systemUserManager)==adapter)+" fetcher_adapter_also_covers_attribution_contexts=yes no_permission_grant=yes no_UID_override=yes system_context_class="+systemContext.getClass().getName()+" same_as_provider_context="+(((android.content.ContentProvider)originalProvider).getContext()==systemContext)+" system_um_identity="+System.identityHashCode(systemUserManager)+" provider_um_identity="+System.identityHashCode(manager));System.err.flush();
                    }else{
                        System.err.println("KealVM_PROVIDER_RESTRICTIONS_SYSTEM_CLIENT_UNAVAILABLE resolved="+(systemUserManager!=null)+" same_instance_as_provider="+(systemUserManager==manager)+" no_permission_grant=yes");System.err.flush();
                    }
                }catch(Throwable systemClientFailure){
                    System.err.println("KealVM_PROVIDER_RESTRICTIONS_SYSTEM_CLIENT_FAILED no_permission_grant=yes no_UID_override=yes");systemClientFailure.printStackTrace(System.err);System.err.flush();
                }
            }catch(Throwable failure){System.err.println("KealVM_PROVIDER_RESTRICTIONS_CLIENT_FAILED no_callback_skipped=yes no_ready_claim=yes");failure.printStackTrace(System.err);System.err.flush();}
        });
        if(!queued)throw new IOException("Original provider Looper refused bounded preparation task");
    }

    /**
     * NetworkStatsService's BpfNetMaps expects privileged /sys/fs/bpf maps.
     * The app-private process has neither CAP_BPF nor a writable guest BPF fs.
     * Install empty in-memory IBpfMap facades before the original connectivity
     * service is constructed. Reads are empty, writes are discarded, and no
     * kernel map or traffic statistic is fabricated.
     */
    private static void installMissingBpfMapCompatibility() throws Exception {
        Class<?> systemServiceManager=Class.forName("com.android.server.SystemServiceManager");
        Class<?> factory=Class.forName("com.android.internal.os.SystemServerClassLoaderFactory");
        Method getOrCreate=factory.getDeclaredMethod("getOrCreateClassLoader",String.class,ClassLoader.class,boolean.class);getOrCreate.setAccessible(true);
        ClassLoader connectivityLoader=(ClassLoader)getOrCreate.invoke(null,"/apex/com.android.tethering/javalib/service-connectivity.jar",systemServiceManager.getClassLoader(),false);
        Class<?> loaderAnchor=Class.forName("com.android.server.NetworkStatsServiceInitializer",true,connectivityLoader);
        Class<?> maps=Class.forName("android.net.connectivity.com.android.server.BpfNetMaps",true,loaderAnchor.getClassLoader());
        Class<?> mapApi=Class.forName("android.net.connectivity.com.android.net.module.util.IBpfMap",true,loaderAnchor.getClassLoader());
        Class<?> bpfMap=Class.forName("android.net.connectivity.com.android.net.module.util.BpfMap",true,loaderAnchor.getClassLoader());
        int nativeResult=nativeInstallBpfMapFallback(bpfMap);
        if(nativeResult!=0)throw new IOException("BpfMap native fallback registration failed: "+nativeResult);
        Object emptyMap=Proxy.newProxyInstance(mapApi.getClassLoader(),new Class<?>[]{mapApi},(proxy,method,args)->{
            String name=method.getName();
            if(name.equals("toString"))return "KealVMEmptyBpfMap";
            if(name.equals("hashCode"))return System.identityHashCode(proxy);
            if(name.equals("equals"))return proxy==args[0];
            Class<?> type=method.getReturnType();
            if(type==Void.TYPE)return null;
            if(type==Boolean.TYPE){if(name.equals("isEmpty"))return true;return false;}
            if(type==Byte.TYPE)return (byte)0;
            if(type==Short.TYPE)return (short)0;
            if(type==Integer.TYPE)return 0;
            if(type==Long.TYPE)return 0L;
            if(type==Float.TYPE)return 0f;
            if(type==Double.TYPE)return 0d;
            if(type.isArray())return Array.newInstance(type.getComponentType(),0);
            if(type==String.class)return "";
            return null;
        });
        int installed=0;
        for(String fieldName:new String[]{"sConfigurationMap","sUidOwnerMap","sUidPermissionMap","sCookieTagMap","sDataSaverEnabledMap","sIngressDiscardMap"}){
            Field field=maps.getDeclaredField(fieldName);field.setAccessible(true);field.set(null,emptyMap);installed++;
        }
        Field initialized=maps.getDeclaredField("sInitialized");initialized.setAccessible(true);initialized.setBoolean(null,true);
        System.err.println("KealVM_BPF_COMPAT_MAPS_INSTALLED maps="+installed+" empty_in_memory=yes kernel_bpf_open=no CAP_BPF_granted=no traffic_stats_fabricated=no map_writes_persisted=no");System.err.flush();
    }

    /**
     * The private guest image has no executable /system/bin/netd.  The original
     * NetdService therefore waits forever for a service which cannot exist in
     * this app-private runtime.  Publish a local INetd-shaped compatibility
     * endpoint before the real SystemServer starts, only to let the original
     * framework continue past its registration handshake.  No interface,
     * route, DNS, firewall, tethering or socket capability is synthesized:
     * state-changing calls are no-ops and queries return empty/default values.
     * The first calls are logged so the next actual framework dependency can be
     * inspected instead of hidden behind a watchdog timeout.
     */
    private static void installMissingNetdCompatibilityService() throws Exception {
        requirePrivateBinderTransport("netd_compat_prepare");
        final Class<?> netdApi=Class.forName("android.net.INetd");
        final String descriptor="android.net.INetd";
        Class<?> manager=Class.forName("android.os.ServiceManager");
        Method check=manager.getDeclaredMethod("checkService",String.class);
        Object prior=check.invoke(null,"netd");
        if(prior!=null){
            System.err.println("KealVM_NETD_COMPAT_SERVICE_SKIPPED existing_service=yes no_replacement=yes");System.err.flush();return;
        }
        final Binder[] holder=new Binder[1];
        final int[] calls=new int[]{0};
        Object implementation=Proxy.newProxyInstance(netdApi.getClassLoader(),new Class<?>[]{netdApi},(proxy,method,args)->{
            String name=method.getName();
            if(name.equals("asBinder"))return holder[0];
            if(name.equals("toString"))return "KealVMMissingNetdCompatibility";
            if(name.equals("hashCode"))return System.identityHashCode(proxy);
            if(name.equals("equals"))return proxy==args[0];
            synchronized(calls){if(calls[0]<96){System.err.println("KealVM_NETD_COMPAT_CALL method="+name+" return="+method.getReturnType().getName()+" call_index="+calls[0]);System.err.flush();calls[0]++;}}
            if(name.equals("getInterfaceVersion"))return 15;
            if(name.equals("getInterfaceHash"))return "2be6ff6fb01645cdddb3bb60f6de5727e5733267";
            Class<?> type=method.getReturnType();
            if(type==Void.TYPE)return null;
            if(type==Boolean.TYPE)return false;
            if(type==Byte.TYPE)return (byte)0;
            if(type==Short.TYPE)return (short)0;
            if(type==Integer.TYPE)return 0;
            if(type==Long.TYPE)return 0L;
            if(type==Float.TYPE)return 0f;
            if(type==Double.TYPE)return 0d;
            if(type==Character.TYPE)return (char)0;
            if(type.isArray())return Array.newInstance(type.getComponentType(),0);
            if(type==String.class)return "";
            if(Collection.class.isAssignableFrom(type))return new ArrayList<>();
            if(Map.class.isAssignableFrom(type))return new HashMap<>();
            return null;
        });
        if(!(implementation instanceof android.os.IInterface))throw new IOException("INetd compatibility object is not IInterface");
        Binder binder=new Binder();holder[0]=binder;binder.attachInterface((android.os.IInterface)implementation,descriptor);
        Method add=manager.getDeclaredMethod("addService",String.class,IBinder.class);
        requirePrivateBinderTransport("netd_compat_commit");
        add.invoke(null,"netd",binder);
        Object installed=check.invoke(null,"netd");
        if(installed==null)throw new IOException("Missing netd compatibility service was not published");
        System.err.println("KealVM_NETD_COMPAT_SERVICE_INSTALLED service=netd local_INetd_interface=yes original_netd_executable_present=no network_state_synthesized=no route_or_dns_forged=no stateful_netd_backend=no");System.err.flush();
    }

    public static void main(String[] args) throws Throwable {
        loadTransportObserver();
        installEarlyWtfSink();
        String value=System.getenv("KEAL_VM_GUEST_ROOT");if(value==null)throw new IOException("Private guest root missing");
        File root=new File(value).getCanonicalFile();service=new ApexCatalog(root);
        Class<?> manager=Class.forName("android.os.ServiceManager");Method add=manager.getDeclaredMethod("addService",String.class,IBinder.class);add.invoke(null,"apexservice",service);
        IBinder prior=(IBinder)manager.getDeclaredMethod("checkService",String.class).invoke(null,"permission");
        if(prior!=null)throw new IOException("Unexpected existing permission authority; refusing to replace it");
        add.invoke(null,"permission",new BootstrapPermission());
        System.err.println("KealVM_BOOTSTRAP_PERMISSION_REGISTERED policy=app-private-display-uid-v1 target=actual-private-app-uid permission=android.permission.ACCESS_SURFACE_FLINGER other_permissions=deny package_operations=unsupported");
        int activeCount=0;for(Module module:service.modules)if(module.active)activeCount++;
        System.err.println("KealVM_APEX_CATALOG_REGISTERED active_modules="+activeCount+" factory_packages="+service.modules.size()+" actual_uid="+android.os.Process.myUid()+" factory_materialized=yes privileged_apexd=no");System.err.flush();
        installProviderMetadataClient();
        installWifiTelephonyAppOpsClient();
        installInternalUserReadClient();
        installLocalCoreCompatCache(root);
        installInternalRoleVisibility(root);
        installMissingNetdCompatibilityService();
        prewarmOriginalUserBadging();
        publishOriginalActivityWhenStarted();
        reportOriginalHealthInfo();
        // Keep original services.jar/SystemServer code and normal failure behavior.
        // There is no boot-completed setter, fake process identity, success exit or
        // handler replacing a missing framework service after this call.
        prefetchStandaloneSystemServerJars();
        installMissingBpfMapCompatibility();
        try {Class.forName("com.android.server.SystemServer").getMethod("main",String[].class).invoke(null,(Object)args);}
        catch(InvocationTargetException error){
            Throwable failure=error.getCause();
            try {reportAlarmPackageFailure(failure);} catch(Throwable ignored){ /* Keep original failure. */ }
            try {observeStandaloneSystemServerJarGate(failure);} catch(Throwable ignored){ /* Observation only. */ }
            throw failure;
        }
    }

    /** Observation only, runs after the original failure while the original
     * Process/PM objects are still alive. It reproduces exactly what
     * SystemServiceManager.isJarInTestApex computes and prints the real values.
     * It never changes flags, never installs a package and never claims the
     * gate passed. */
    /** DIAGNOSTIC ONLY. Runs exclusively inside the failure path to record why the
     * original standalone-jar gate rejected a jar. It performs read-only lookups
     * and never alters the gate result, the boot verdict, or any package state.
     * Remove or keep behind an explicit debug flag before a production build. */
    static void observeStandaloneSystemServerJarGate(Throwable failure){
        final String jar="/apex/com.android.btservices/javalib/service-bluetooth.jar";
        try{
            Object thread=Class.forName("android.app.ActivityThread").getMethod("currentActivityThread").invoke(null);
            Object context=thread==null?null:Class.forName("android.app.ActivityThread").getMethod("getSystemContext").invoke(thread);
            System.err.println("KealVM_APEX_JAR_GATE thread="+(thread!=null)+" context="+(context!=null)+" failure="+failure);System.err.flush();
            if(context==null)return;
            Object pm=context.getClass().getMethod("getPackageManager").invoke(context);
            java.nio.file.Path path=java.nio.file.Paths.get(jar);
            String module=path.getName(1).toString();
            Class<?> apex=Class.forName("com.android.server.pm.ApexManager");
            Object mgr=apex.getMethod("getInstance").invoke(null);
            Object pkgName=apex.getMethod("getActivePackageNameForApexModuleName",String.class).invoke(mgr,module);
            System.err.println("KealVM_APEX_JAR_GATE module="+module+" activePackageName="+pkgName);System.err.flush();
            if(pkgName==null)return;
            Class<?> flagClass=Class.forName("android.content.pm.PackageManager$PackageInfoFlags");
            Object flags=flagClass.getMethod("of",long.class).invoke(null,0x40000000L);
            Object info;
            try{
                info=pm.getClass().getMethod("getPackageInfo",String.class,flagClass).invoke(pm,pkgName,flags);
            }catch(java.lang.reflect.InvocationTargetException error){
                System.err.println("KealVM_APEX_JAR_GATE getPackageInfo=threw cause="+error.getCause());System.err.flush();return;
            }
            if(info==null){System.err.println("KealVM_APEX_JAR_GATE getPackageInfo=null");System.err.flush();return;}
            Object appInfo=info.getClass().getField("applicationInfo").get(info);
            int appFlags=appInfo.getClass().getField("flags").getInt(appInfo);
            System.err.println("KealVM_APEX_JAR_GATE appFlags=0x"+Integer.toHexString(appFlags)+" FLAG_SYSTEM="+((appFlags&0x100)!=0));System.err.flush();
        }catch(Throwable error){
            System.err.println("KealVM_APEX_JAR_GATE observe_error="+error);System.err.flush();
        }
    }

    /** The original init exports STANDALONE_SYSTEMSERVER_JARS and zygote preloads
     * a ClassLoader for each of those jars before forking system_server, using
     * ZygoteInit.getOrCreateSystemServerClassLoader() as the parent. This process
     * is started directly from a PathClassLoader built from CLASSPATH
     * (bootstrap + SYSTEMSERVERCLASSPATH), so SystemServiceManager lives in that
     * loader. Zygote's prefetch parent is a separate loader over
     * SYSTEMSERVERCLASSPATH, which would resolve SystemService to a second Class
     * object and make startServiceFromJar's isAssignableFrom check fail. Use the
     * original factory with the same parent that startServiceFromJar passes, so
     * the cached loaders and the framework code share one class identity. The jar
     * list is the guest environment value, unmodified. */
    static void prefetchStandaloneSystemServerJars(){
        try{
            String jars=System.getenv("STANDALONE_SYSTEMSERVER_JARS");
            Class<?> zygote=Class.forName("com.android.internal.os.ZygoteInit");
            java.lang.reflect.Method profile=zygote.getDeclaredMethod("shouldProfileSystemServer");
            profile.setAccessible(true);
            boolean profiling=(Boolean)profile.invoke(null);
            if(profiling||jars==null||jars.isEmpty()){
                System.err.println("KealVM_STANDALONE_JAR_PREFETCH invoked=no profiling="+profiling+" env_present="+(jars!=null));System.err.flush();
                return;
            }
            Class<?> manager=Class.forName("com.android.server.SystemServiceManager");
            ClassLoader parent=manager.getClassLoader();
            Class<?> factory=Class.forName("com.android.internal.os.SystemServerClassLoaderFactory");
            java.lang.reflect.Method create=factory.getDeclaredMethod("createClassLoader",String.class,ClassLoader.class);
            create.setAccessible(true);
            int count=0;
            for(String jar:jars.split(":")){
                if(jar.isEmpty())continue;
                create.invoke(null,jar,parent);
                count++;
            }
            System.err.println("KealVM_STANDALONE_JAR_PREFETCH invoked=yes jars="+count+" parent_is_systemservicemanager_loader=yes original_factory=SystemServerClassLoaderFactory.createClassLoader");System.err.flush();
        }catch(Throwable error){
            System.err.println("KealVM_STANDALONE_JAR_PREFETCH invoked=no error="+error);System.err.flush();
        }
    }
}
