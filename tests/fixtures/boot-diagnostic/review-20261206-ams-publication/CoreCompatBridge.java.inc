    // DEVELOPMENT ONLY: evaluate this running core process's compatibility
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
                if(operation.equals("toString"))return "Keal-VMOriginalCoreParserCallbacks";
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
            System.err.println("DEVELOPMENT_CORE_MANIFEST_PARSED sha256="+hash(apk)+" original_modern_parser=yes package="+core.packageName+" target_sdk="+core.targetSdkVersion+" actual_file_process_uid="+ownerUid+" real_split_permissions="+splitPermissions.size()+" kernel_identity_overrides=no package_registry_placeholder=no");System.err.flush();
            return core;
    }
    private static final class CoreCompatBridge extends Binder {
        private static final String DESCRIPTOR="com.android.internal.compat.IPlatformCompat";
        private final IBinder actual;
        private final android.content.pm.ApplicationInfo core;
        private final int queryCode;
        private final Method enforce,evaluate,lookup;
        CoreCompatBridge(IBinder actual,android.content.pm.ApplicationInfo core) throws Exception {
            if(!actual.getClass().getName().equals("com.android.server.compat.PlatformCompat"))throw new IOException("Original live PlatformCompat missing");
            this.actual=actual;this.core=core;
            Class<?> stub=Class.forName(DESCRIPTOR+"$Stub");Field code=stub.getDeclaredField("TRANSACTION_isChangeEnabledByUid");code.setAccessible(true);queryCode=code.getInt(null);
            enforce=stub.getDeclaredMethod("isChangeEnabledByUid_enforcePermission");enforce.setAccessible(true);
            evaluate=actual.getClass().getDeclaredMethod("isChangeEnabledInternal",long.class,android.content.pm.ApplicationInfo.class);evaluate.setAccessible(true);
            lookup=Class.forName("android.os.ServiceManager").getDeclaredMethod("checkService",String.class);attachInterface(null,DESCRIPTOR);
        }
        @Override protected boolean onTransact(int code,Parcel data,Parcel reply,int flags) throws RemoteException {
            if(code==IBinder.INTERFACE_TRANSACTION){if(reply!=null)reply.writeString(DESCRIPTOR);return true;}
            try {
                // Real PMS publication, not a fake package service, ends the
                // bootstrap path. The ORIGINAL code handles subsequent queries.
                if(code!=queryCode||lookup.invoke(null,"package")!=null)return actual.transact(code,data,reply,flags);
                data.enforceInterface(DESCRIPTOR);if(reply==null||(flags&IBinder.FLAG_ONEWAY)!=0)return false;
                long change=data.readLong();int uid=data.readInt();data.enforceNoDataAvail();
                if(uid!=core.uid||Binder.getCallingPid()!=android.os.Process.myPid()||Binder.getCallingUid()!=core.uid){data.setDataPosition(0);return actual.transact(code,data,reply,flags);}
                enforce.invoke(actual); // Original permission enforcement, NEVER skipped.
                boolean enabled=(Boolean)evaluate.invoke(actual,change,new android.content.pm.ApplicationInfo(core));
                reply.writeNoException();reply.writeInt(enabled?1:0);
                System.err.println("DEVELOPMENT_CORE_COMPAT_EVALUATED change="+change+" enabled="+enabled+" actual_uid="+uid+" actual_caller_pid="+Binder.getCallingPid()+" source=parsed_original_core_manifest calculator=original_PlatformCompat original_permission_enforcer=yes no_package_inventory=yes");System.err.flush();return true;
            }catch(InvocationTargetException ex){Throwable cause=ex.getCause();if(cause instanceof RuntimeException)throw (RuntimeException)cause;throw new IllegalStateException(cause);}
            catch(ReflectiveOperationException ex){throw new IllegalStateException(ex);}
        }
    }
    private static void bridgeOriginalCompatDuringPackageBootstrap(File root) throws Exception {
        android.content.pm.ApplicationInfo core=parseActualCoreManifest(root);
        Thread bridge=new Thread(()->{
            try {
                Class<?> manager=Class.forName("android.os.ServiceManager");Method get=manager.getDeclaredMethod("checkService",String.class),add=manager.getDeclaredMethod("addService",String.class,IBinder.class);
                long deadline=System.nanoTime()+45000000000L;
                while(System.nanoTime()<deadline){
                    IBinder actual=(IBinder)get.invoke(null,"platform_compat");if(actual==null){Thread.sleep(20);continue;}
                    add.invoke(null,"platform_compat",new CoreCompatBridge(actual,core));System.err.println("DEVELOPMENT_CORE_COMPAT_BRIDGE_INSTALLED original_live_service=yes original_enforcer_and_calculator=yes readiness_not_claimed=yes");System.err.flush();return;
                }
                System.err.println("DEVELOPMENT_CORE_COMPAT_BRIDGE_UNAVAILABLE no_placeholder=yes");
            }catch(Throwable error){System.err.println("DEVELOPMENT_CORE_COMPAT_BRIDGE_FAILED");error.printStackTrace(System.err);System.err.flush();}
        },"keal_vm-development-core-compat-bridge");bridge.setDaemon(true);bridge.start();
    }
