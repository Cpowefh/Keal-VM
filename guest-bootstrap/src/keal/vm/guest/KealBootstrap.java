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
    private static native int nativePrivateBinderStatus();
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
            if(!bootstrapThread||!actualSelfCaller||!unpublished||!sameLiveComputer||!actualUid||!callerSettingAbsent||user!=0)return null;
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
    private static void installInternalRoleVisibility(File root) {
        final Thread bootstrapThread=Thread.currentThread();final int pid=android.os.Process.myPid(),uid=android.os.Process.myUid();
        Thread installer=new Thread(()->{
            List<Object[]> adapted=new ArrayList<>();Field restoreField=null;
            try {
                Method local=Class.forName("com.android.server.LocalServices").getDeclaredMethod("getService",Class.class);
                Class<?> key=Class.forName("android.content.pm.PackageManagerInternal"),engine=Class.forName("com.android.server.pm.ComputerEngine"),filterType=Class.forName("com.android.server.pm.AppsFilterSnapshot");
                Method lookup=Class.forName("android.os.ServiceManager").getDeclaredMethod("checkService",String.class);
                Field target=engine.getDeclaredField("mAppsFilter");target.setAccessible(true);restoreField=target;
                long deadline=System.nanoTime()+300000000000L;Object last=null;
                while(System.nanoTime()<deadline){
                    if(lookup.invoke(null,"package")!=null)return;
                    Object internal=local.invoke(null,key);if(internal==null){Thread.sleep(10);continue;}
                    if(!internal.getClass().getName().equals("com.android.server.pm.PackageManagerService$PackageManagerInternalImpl"))throw new IOException("Unexpected PM local owner");
                    Field owner=internal.getClass().getDeclaredField("this$0");owner.setAccessible(true);Object pm=owner.get(internal);
                    Field liveField=pm.getClass().getDeclaredField("mLiveComputer");liveField.setAccessible(true);Object live=liveField.get(pm);
                    if(live==null||live==last){Thread.sleep(10);continue;}
                    if(!live.getClass().getName().equals("com.android.server.pm.ComputerLocked"))throw new IOException("Unexpected live computer");
                    Object original=target.get(live);if(original==null){Thread.sleep(10);continue;}if(Proxy.isProxyClass(original.getClass()))throw new IOException("Unexpected preexisting live visibility client");
                    final Object actualPm=pm,actualComputer=live,actualFilter=original;
                    Method originalQuery=Class.forName("com.android.server.pm.resolution.ComponentResolverApi").getDeclaredMethod("queryActivities",Class.forName("com.android.server.pm.Computer"),android.content.Intent.class,String.class,long.class,int.class);originalQuery.setAccessible(true);
                    Field resolverField=engine.getDeclaredField("mComponentResolver");resolverField.setAccessible(true);final Object resolver=resolverField.get(live);
                    Class<?> state=Class.forName("com.android.server.pm.pkg.PackageStateInternal");Method getPkg=state.getMethod("getPkg");Method packageName=Class.forName("com.android.server.pm.pkg.PackageState").getMethod("getPackageName");Method appId=Class.forName("com.android.server.pm.pkg.PackageState").getMethod("getAppId");
                    Object adapter=Proxy.newProxyInstance(filterType.getClassLoader(),new Class<?>[]{filterType},(proxy,method,args)->{
                        if(method.getName().equals("toString"))return "KealVMConstructorRoleVisibility";
                        if(method.getName().equals("hashCode"))return System.identityHashCode(proxy);
                        if(method.getName().equals("equals"))return proxy==args[0];
                        try {
                            boolean self=Thread.currentThread()==bootstrapThread&&Binder.getCallingPid()==pid&&Binder.getCallingUid()==uid;
                            boolean unpublished=lookup.invoke(null,"package")==null;
                            if(method.getName().equals("shouldFilterApplication")&&args.length==5){
                                String role=InternalRoleQueryGate.role(Thread.currentThread()==bootstrapThread,self,unpublished,args[0]==actualComputer,((Integer)args[1])==uid,args[2]==null,(Integer)args[4],Thread.currentThread().getStackTrace());
                                if(role!=null){
                                    Object pkg=getPkg.invoke(args[3]);String name=(String)packageName.invoke(args[3]);int id=(Integer)appId.invoke(args[3]);
                                    if(pkg==null)throw new IOException("Role target has no real parsed package");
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
                    target.set(live,adapter);adapted.add(new Object[]{live,adapter,original});last=live;
                    System.err.println("KealVM_INTERNAL_ROLE_CLIENT_INSTALLED original_global_filter_unchanged=yes actual_uid="+uid+" no_package_added=yes no_permission_granted=yes temporary_constructor_scope=yes");System.err.flush();
                }
                System.err.println("KealVM_INTERNAL_ROLE_CLIENT_WINDOW_EXPIRED no_ready_claim=yes");
            }catch(Throwable error){System.err.println("KealVM_INTERNAL_ROLE_CLIENT_FAILED no_ready_claim=yes");error.printStackTrace(System.err);System.err.flush();}
            finally {
                if(restoreField!=null)for(Object[] entry:adapted)try{if(restoreField.get(entry[0])==entry[1])restoreField.set(entry[0],entry[2]);}catch(Throwable error){System.err.println("KealVM_INTERNAL_ROLE_CLIENT_RESTORE_FAILED");error.printStackTrace(System.err);}
                if(!adapted.isEmpty()){System.err.println("KealVM_INTERNAL_ROLE_CLIENT_RESTORED count="+adapted.size()+" original_global_filter_unchanged=yes");System.err.flush();}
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
                boolean selfRead=false;String selfReadScope="none";
                if(method.getName().equals("checkUidPermission")&&args!=null&&args.length==3){
                    boolean isMain=Thread.currentThread()==main,selfPid=Binder.getCallingPid()==pid,selfUid=Binder.getCallingUid()==uid,targetUid=((Integer)args[0])==uid,unpublished=lookup.invoke(null,"package")==null;
                    StackTraceElement[] stack=Thread.currentThread().getStackTrace();
                    selfRead=SettingsSelfReadGate.permits(isMain,isOriginalPackageHandlerThread(),selfPid,selfUid,targetUid,unpublished,(Integer)args[2],method.getName(),(String)args[1],stack)||AllowlistUserReadGate.permits(isMain,selfPid,selfUid,targetUid,unpublished,(Integer)args[2],method.getName(),(String)args[1],stack)||ProviderUserReadGate.permits(isMain,selfPid,selfUid,targetUid,!unpublished,(Integer)args[2],method.getName(),(String)args[1],stack)||ProviderOnCreateReadGate.permits(isMain,selfPid,selfUid,targetUid,!unpublished,(Integer)args[2],method.getName(),(String)args[1],stack)||ProviderAndroidIdReadGate.permits(isMain,selfPid,selfUid,targetUid,!unpublished,(Integer)args[2],method.getName(),(String)args[1],stack)||ProviderEnsureSettingsReadGate.permits(isMain,selfPid,selfUid,targetUid,!unpublished,(Integer)args[2],method.getName(),(String)args[1],stack)||ProviderSsaidReadGate.permits(isMain,selfPid,selfUid,targetUid,!unpublished,(Integer)args[2],method.getName(),(String)args[1],stack);
                    if(selfRead)selfReadScope=AllowlistUserReadGate.permits(isMain,selfPid,selfUid,targetUid,unpublished,(Integer)args[2],method.getName(),(String)args[1],stack)?"firstboot_allowlist_user_type_read":ProviderUserReadGate.permits(isMain,selfPid,selfUid,targetUid,!unpublished,(Integer)args[2],method.getName(),(String)args[1],stack)?"provider_migration_alive_user_read":"previous_original_internal_read";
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
            if(previous==null||Proxy.isProxyClass(previous.getClass()))throw new IOException("Foreign live Role filter client");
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
            if(previous==null||Proxy.isProxyClass(previous.getClass())||!intent.getPackage().equals(selected.get(pm)))throw new IOException("Foreign Role live filter or nonselected package");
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
            if(ordered(frames,global)||ordered(frames,config))return true;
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
    private static boolean isActualAmsHandlerThread() throws Exception {
        Object local=Class.forName("com.android.server.LocalServices").getMethod("getService",Class.class).invoke(null,Class.forName("android.app.ActivityManagerInternal"));
        if(local==null||!local.getClass().getName().equals("com.android.server.am.ActivityManagerService$LocalService"))return false;
        Field field=local.getClass().getDeclaredField("this$0");field.setAccessible(true);Object ams=field.get(local);
        if(ams==null||!ams.getClass().getName().equals("com.android.server.am.ActivityManagerService"))return false;
        field=ams.getClass().getDeclaredField("mHandler");field.setAccessible(true);Object handler=field.get(ams);
        return handler instanceof android.os.Handler&&((android.os.Handler)handler).getLooper().getThread()==Thread.currentThread();
    }
    /** Original SettingsProvider handler's listener subscription only. No
     * restriction changes, permission grants, synthetic callbacks or UID edits. */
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
                boolean originalRead=CoreAttributionCheckPackageGate.permits(Thread.currentThread()==systemServerMain,selfPid,selfUid,provider.getClass().getName().equals("com.android.providers.settings.SettingsProvider"),currentOwner,uid,queryUid,method.getName(),packageName,frames);
                boolean dropBoxRead=false;
                if(!originalRead&&selfPid&&selfUid&&currentOwner&&queryUid==uid&&"checkPackage".equals(method.getName())&&"android".equals(packageName)){
                    dropBoxRead=DropBoxAttributionGate.permits(isActualAmsHandlerThread(),selfPid,selfUid,currentOwner,uid,queryUid,method.getName(),packageName,frames);
                    if(!dropBoxRead&&DropBoxEntryReadGate.permits(true,selfPid,selfUid,currentOwner,uid,queryUid,method.getName(),packageName,frames))dropBoxRead=isActualIoHandlerThread();
                }
                if(originalRead||dropBoxRead){
                    int count=adaptedReads.incrementAndGet();
                    System.err.println("KealVM_CORE_ATTRIBUTION_PACKAGE_CHECK_ADAPTED package=android caller_uid="+uid+" actual_core_manifest_uid="+uid+" original_AppOps_result="+originalResult+" exact_original_self_read=yes scope="+(dropBoxRead?"original_AMS_DropBox_isTagEnabled":"provider_initialization")+" read_count="+count+" original_AppOps_service_registered=yes package_database_mutated=no permission_grant=no UID_override=no");System.err.flush();return 0;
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
                System.err.println("KealVM_PROVIDER_RESTRICTIONS_CLIENT_INSTALLED exact_provider_instance=yes original_handler_thread=yes all_nonmatching_calls_delegate=yes no_permission_grant=yes no_ready_claim=yes");System.err.flush();
            }catch(Throwable failure){System.err.println("KealVM_PROVIDER_RESTRICTIONS_CLIENT_FAILED no_callback_skipped=yes no_ready_claim=yes");failure.printStackTrace(System.err);System.err.flush();}
        });
        if(!queued)throw new IOException("Original provider Looper refused bounded preparation task");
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
        installInternalUserReadClient();
        installLocalCoreCompatCache(root);
        installInternalRoleVisibility(root);
        prewarmOriginalUserBadging();
        publishOriginalActivityWhenStarted();
        reportOriginalHealthInfo();
        // Keep original services.jar/SystemServer code and normal failure behavior.
        // There is no boot-completed setter, fake process identity, success exit or
        // handler replacing a missing framework service after this call.
        try {Class.forName("com.android.server.SystemServer").getMethod("main",String[].class).invoke(null,(Object)args);}
        catch(InvocationTargetException error){
            Throwable failure=error.getCause();
            try {reportAlarmPackageFailure(failure);} catch(Throwable ignored){ /* Keep original failure. */ }
            throw failure;
        }
    }
}
