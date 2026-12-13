    /** Original LIST_config map reads during bounded AMS provider initialization.
     * GET_config is a single-setting operation; LIST_namespaces_config is a set.
     * Neither is interchangeable with LIST_config. Public attribution is unchanged. */
    static final class OriginalConfigReadGate {
        static boolean permits(boolean main,boolean selfPid,boolean selfUid,boolean actualProvider,boolean actualAttribution,String method,String authority,String operation,android.os.Bundle extras,StackTraceElement[] frames){
            return permitsPrefix(main,selfPid,selfUid,actualProvider,actualAttribution,method,authority,operation,extras==null?null:extras.getString("_prefix"),frames);
        }
        static boolean permitsPrefix(boolean main,boolean selfPid,boolean selfUid,boolean actualProvider,boolean actualAttribution,String method,String authority,String operation,String prefix,StackTraceElement[] frames){
            if(!main||!selfPid||!selfUid||!actualProvider||!actualAttribution||!"call".equals(method)||!"settings".equals(authority)||!"LIST_config".equals(operation)||prefix==null||prefix.length()<2||prefix.length()>256||!prefix.matches("[a-z][a-z0-9_.]*/")||frames==null)return false;
            boolean cache=false,config=false,providers=false,other=false,constants=false,constantsStart=false,dropboxInit=false,dropboxClient=false,coreConfig=false,coreSend=false,coreCtor=false,cachedInit=false,oomInit=false,deviceLifecycle=false,systemStart=false,featureFlags=false,ecmManagerCtor=false,ecmCtor=false;
            for(StackTraceElement frame:frames){if(frame==null)return false;String c=frame.getClassName(),m=frame.getMethodName();
                if(c.equals("android.provider.Settings$NameValueCache")&&m.equals("getStringsForPrefixStripPrefix"))cache=true;
                if(c.equals("android.provider.Settings$Config")&&m.equals("getStrings"))config=true;
                if(c.equals("com.android.server.am.ContentProviderHelper")&&m.equals("installSystemProviders"))providers=true;
                if(c.equals("com.android.server.SystemServer")&&m.equals("startOtherServices"))other=true;
                if(c.equals("com.android.server.am.ActivityManagerConstants")&&m.equals("loadDeviceConfigConstants"))constants=true;
                if(c.equals("com.android.server.am.ActivityManagerConstants")&&m.equals("start"))constantsStart=true;
                if(c.equals("com.android.server.am.DropboxRateLimiter")&&m.equals("init"))dropboxInit=true;
                if(c.equals("com.android.server.am.ActivityManagerService")&&m.equals("initDropboxRateLimiter"))dropboxClient=true;
                if(c.equals("com.android.server.am.CoreSettingsObserver")&&m.equals("populateSettingsFromDeviceConfig"))coreConfig=true;
                if(c.equals("com.android.server.am.CoreSettingsObserver")&&m.equals("sendCoreSettings"))coreSend=true;
                if(c.equals("com.android.server.am.CoreSettingsObserver")&&m.equals("<init>"))coreCtor=true;
                if(c.equals("com.android.server.am.CachedAppOptimizer")&&m.equals("init"))cachedInit=true;
                if(c.equals("com.android.server.am.OomAdjuster")&&m.equals("initSettings"))oomInit=true;
                if(c.equals("com.android.server.deviceconfig.DeviceConfigInit$Lifecycle")&&m.equals("onStart"))deviceLifecycle=true;
                if(c.equals("com.android.server.SystemServiceManager")&&m.equals("startService"))systemStart=true;
                if(c.equals("com.android.permission.jarjar.android.permission.flags.FeatureFlagsImpl")&&m.equals("load_overrides_permissions"))featureFlags=true;
                if(c.equals("com.android.ecm.EnhancedConfirmationManagerLocalImpl")&&m.equals("<init>"))ecmManagerCtor=true;
                if(c.equals("com.android.ecm.EnhancedConfirmationService")&&m.equals("<init>"))ecmCtor=true;
                if(c.equals("com.android.providers.settings.SettingsProvider")&&(m.startsWith("mutate")||m.startsWith("insert")||m.startsWith("update")||m.startsWith("delete")||m.startsWith("reset")))return false;
            }
            return cache&&config&&other&&((providers&&((constants&&constantsStart)||(dropboxInit&&dropboxClient&&constantsStart)||(coreConfig&&coreSend&&coreCtor)||(cachedInit&&oomInit)))||(deviceLifecycle&&systemStart)||(featureFlags&&ecmManagerCtor&&ecmCtor&&systemStart));
        }
    }
    private static final java.util.concurrent.atomic.AtomicBoolean configReadClientInstalled=new java.util.concurrent.atomic.AtomicBoolean();
    private static void installOriginalConfigReadClient() throws Exception {
        if(!configReadClientInstalled.compareAndSet(false,true))return;
        final Thread main=Thread.currentThread();final int pid=android.os.Process.myPid(),uid=android.os.Process.myUid();
        Class<?> config=Class.forName("android.provider.Settings$Config");Field holderField=config.getDeclaredField("sProviderHolder");holderField.setAccessible(true);Object holder=holderField.get(null);
        Field client=holder.getClass().getDeclaredField("mContentProvider"),lockField=holder.getClass().getDeclaredField("mLock");client.setAccessible(true);lockField.setAccessible(true);
        final Object lock=lockField.get(holder),prior; synchronized(lock){prior=client.get(holder);}
        if(prior!=null&&!prior.getClass().getName().equals("android.content.ContentProvider$Transport"))throw new IOException("Foreign config provider client");
        final Class<?> api=Class.forName("android.content.IContentProvider");
        final java.util.concurrent.atomic.AtomicBoolean publicDenialChecked=new java.util.concurrent.atomic.AtomicBoolean();
        Object adapter=Proxy.newProxyInstance(api.getClassLoader(),new Class<?>[]{api},(proxy,method,args)->{
            if(method.getName().equals("toString"))return "Keal-VMOriginalAMSConfigReadClient";
            if(method.getName().equals("hashCode"))return System.identityHashCode(proxy);
            if(method.getName().equals("equals"))return proxy==args[0];
            try{
                Object current=Class.forName("android.app.ActivityThread").getMethod("currentActivityThread").invoke(null);
                Field mapField=current.getClass().getDeclaredField("mProviderMap");mapField.setAccessible(true);Object map=mapField.get(current);Object provider=null;
                synchronized(map){for(Object record:((Map<?,?>)map).values()){
                    Field value=record.getClass().getDeclaredField("mLocalProvider");value.setAccessible(true);Object local=value.get(record);
                    if(local!=null&&local.getClass().getName().equals("com.android.providers.settings.SettingsProvider")){
                        if(provider!=null&&provider!=local)throw new IOException("Ambiguous config provider");provider=local;
                    }
                }}
                if(provider==null)throw new IOException("Original settings provider not published");
                Object actual=android.content.ContentProvider.class.getMethod("getIContentProvider").invoke(provider);
                if(prior!=null&&prior!=actual)throw new IOException("Config provider client owner changed");
                boolean shape=args!=null&&args.length==5&&args[1] instanceof String&&args[2] instanceof String&&args[3]==null&&(args[4] instanceof android.os.Bundle);
                android.os.Bundle extras=shape?(android.os.Bundle)args[4]:null;boolean attribution=false;
                if(shape){Object source=args[0];if(source!=null&&source.getClass().getName().equals("android.content.AttributionSource")){
                    Object sourceUid=source.getClass().getMethod("getUid").invoke(source),sourcePackage=source.getClass().getMethod("getPackageName").invoke(source),sourceNext=source.getClass().getMethod("getNext").invoke(source);
                    attribution=Integer.valueOf(uid).equals(sourceUid)&&"android".equals(sourcePackage)&&sourceNext==null;
                }}
                boolean actualProvider=actual!=null&&actual.getClass().getName().equals("android.content.ContentProvider$Transport");
                if(shape&&OriginalConfigReadGate.permits(Thread.currentThread()==main,Binder.getCallingPid()==pid,Binder.getCallingUid()==uid,actualProvider,attribution,method.getName(),(String)args[1],(String)args[2],extras,Thread.currentThread().getStackTrace())){
                    if(publicDenialChecked.compareAndSet(false,true)){
                        try{method.invoke(actual,args);throw new IOException("Original config public read unexpectedly allowed mismatched package UID");}
                        catch(InvocationTargetException expected){if(!(expected.getCause() instanceof SecurityException))throw expected;}
                        java.util.concurrent.atomic.AtomicReference<Throwable> negative=new java.util.concurrent.atomic.AtomicReference<>();
                        Thread outsider=new Thread(()->{try{method.invoke(proxy,args);negative.set(new IOException("Foreign config read unexpectedly adapted"));}catch(InvocationTargetException expected){if(!(expected.getCause() instanceof SecurityException))negative.set(expected.getCause());}catch(Throwable error){negative.set(error);}},"keal_vm-config-read-negative");outsider.setDaemon(true);outsider.start();outsider.join(2000);
                        if(outsider.isAlive()||negative.get()!=null)throw new IOException("Original foreign config denial not verified",negative.get());
                    }
                    Field providerLock=provider.getClass().getDeclaredField("mLock");providerLock.setAccessible(true);
                    Method prefixMethod=provider.getClass().getDeclaredMethod("getSettingPrefix",android.os.Bundle.class),all=provider.getClass().getDeclaredMethod("getAllConfigFlags",String.class),tracking=provider.getClass().getDeclaredMethod("isTrackingGeneration",android.os.Bundle.class),pack=provider.getClass().getDeclaredMethod("packageValuesForCallResult",String.class,HashMap.class,boolean.class);
                    for(Method x:new Method[]{prefixMethod,all,tracking,pack})x.setAccessible(true);
                    String prefix=(String)prefixMethod.invoke(null,extras);if(prefix==null||!prefix.equals(extras.getString("_prefix")))throw new IOException("Original config prefix parser mismatch");
                    android.os.Bundle result;boolean tracked;int entries;boolean generationPresent;
                    synchronized(providerLock.get(provider)){
                        Object raw=all.invoke(provider,prefix);if(!(raw instanceof HashMap))throw new IOException("Original config map result type changed");HashMap<?,?> original=(HashMap<?,?>)raw;HashMap<?,?> snapshot=new HashMap<>(original);
                        tracked=(Boolean)tracking.invoke(provider,extras);Object packaged=pack.invoke(provider,prefix,original,tracked);
                        if(!(packaged instanceof android.os.Bundle))throw new IOException("Original config bundle type changed");result=(android.os.Bundle)packaged;
                        Object value=result.getSerializable("value");if(!(value instanceof HashMap)||!snapshot.equals(value))throw new IOException("LIST_config must return original value HashMap, not namespace set or empty fallback");
                        if(!snapshot.equals(all.invoke(provider,prefix)))throw new IOException("Original config map changed during locked read");
                        entries=snapshot.size();generationPresent=result.containsKey("_track_generation");
                    }
                    System.err.println("DEVELOPMENT_ORIGINAL_AMS_CONFIG_READ operation=LIST_config prefix="+prefix+" source=original_SettingsProvider_getAllConfigFlags original_result_packager=packageValuesForCallResult result_value_type=HashMap source_map_result_equality_verified=yes source_entry_count="+entries+" generation_requested="+tracked+" generation_metadata_present="+generationPresent+" original_public_attribution=SecurityException nonmatching_local_client=SecurityException actual_UID="+uid+" package_UID_not_changed=yes storage_not_written_by_client=yes values_not_logged=yes no_default_or_fake_value=yes");System.err.flush();return result;
                }
                return method.invoke(actual,args);
            }catch(InvocationTargetException error){throw error.getCause();}
        });
        synchronized(lock){if(client.get(holder)!=prior)throw new IOException("Original config provider changed while attaching");client.set(holder,adapter);}
        System.err.println("DEVELOPMENT_ORIGINAL_CONFIG_READ_CLIENT_INSTALLED scope=original_AMS_DeviceConfig_start_only LIST_config_prefix_only=yes all_nonmatching_calls_delegate=yes no_permission_or_AppOps_grant=yes no_package_UID_override=yes no_ready_claim=yes");System.err.flush();
    }
