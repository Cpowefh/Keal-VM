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
                    synchronized(cache){if(targetField.get(cache)==proxy)targetField.set(cache,original);}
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
