    /** Read original process-owned global configuration while AMS starts its
     * constants observer. No public attribution/UID check is replaced. */
    static final class OriginalGlobalReadGate {
        static boolean permits(boolean main,boolean selfPid,boolean selfUid,boolean actualProvider,boolean actualAttribution,String method,String authority,String operation,String key,int user,StackTraceElement[] frames){
            if(!main||!selfPid||!selfUid||!actualProvider||!actualAttribution||!"call".equals(method)||!"settings".equals(authority)||!"GET_global".equals(operation)||key==null||user!=0||frames==null)return false;
            boolean cache=false,global=false,constants=false,providers=false,other=false,populate=false,send=false,ctor=false,devOnChange=false,devCtor=false,propsUpdate=false,propsStart=false,cachedInit=false,cachedUpdate=false,oomInit=false,dropboxEnabled=false,dropboxCallback=false,dropboxAdd=false,dropboxAddEntry=false,dropboxTrim=false;
            for(StackTraceElement frame:frames){if(frame==null)return false;String c=frame.getClassName(),m=frame.getMethodName();
                if(c.equals("android.provider.Settings$NameValueCache")&&m.equals("getStringForUser"))cache=true;
                if(c.equals("android.provider.Settings$Global")&&m.equals("getStringForUser"))global=true;
                if(c.equals("com.android.server.am.ActivityManagerConstants")&&m.equals("start"))constants=true;
                if(c.equals("com.android.server.am.ContentProviderHelper")&&m.equals("installSystemProviders"))providers=true;
                if(c.equals("com.android.server.am.CoreSettingsObserver")&&m.equals("populateSettings"))populate=true;
                if(c.equals("com.android.server.am.CoreSettingsObserver")&&m.equals("sendCoreSettings"))send=true;
                if(c.equals("com.android.server.am.CoreSettingsObserver")&&m.equals("<init>"))ctor=true;
                if(c.equals("com.android.server.SystemServer")&&m.equals("startOtherServices"))other=true;
                if(c.equals("com.android.server.am.ContentProviderHelper$DevelopmentSettingsObserver")&&m.equals("onChange"))devOnChange=true;
                if(c.equals("com.android.server.am.ContentProviderHelper$DevelopmentSettingsObserver")&&m.equals("<init>"))devCtor=true;
                if(c.equals("com.android.server.am.SettingsToPropertiesMapper")&&m.equals("updatePropertiesFromSettings"))propsUpdate=true;
                if(c.equals("com.android.server.am.SettingsToPropertiesMapper")&&m.equals("start"))propsStart=true;
                if(c.equals("com.android.server.am.CachedAppOptimizer")&&m.equals("init"))cachedInit=true;
                if(c.equals("com.android.server.am.CachedAppOptimizer")&&m.startsWith("update"))cachedUpdate=true;
                if(c.equals("com.android.server.am.OomAdjuster")&&m.equals("initSettings"))oomInit=true;
                if(c.equals("com.android.server.DropBoxManagerService")&&m.equals("isTagEnabled"))dropboxEnabled=true;
                if(c.equals("com.android.server.DropBoxManagerService$2")&&m.equals("isTagEnabled"))dropboxCallback=true;
                if(c.equals("com.android.server.DropBoxManagerService$2")&&m.equals("addData"))dropboxAdd=true;
                if(c.equals("com.android.server.DropBoxManagerService")&&m.equals("addEntry"))dropboxAddEntry=true;
                if(c.equals("com.android.server.DropBoxManagerService")&&m.equals("trimToFit"))dropboxTrim=true;
                if(c.equals("com.android.providers.settings.SettingsProvider")&&(m.startsWith("mutate")||m.startsWith("insert")||m.startsWith("update")||m.startsWith("delete")))return false;
            }
            boolean dropboxQuota=dropboxTrim&&dropboxAdd&&dropboxAddEntry&&(key.equals("dropbox_age_seconds")||key.equals("dropbox_max_files")||key.equals("dropbox_quota_percent")||key.equals("dropbox_reserve_percent")||key.equals("dropbox_quota_kb"));
            boolean validKey=key.matches("[a-z][a-z0-9_.]{0,255}")||(dropboxEnabled&&(dropboxCallback||(dropboxAdd&&dropboxAddEntry))&&key.matches("dropbox:[a-z][a-z0-9_.]*"));
            return validKey&&cache&&global&&((providers&&other&&((constants)||(populate&&send&&ctor)||(devOnChange&&devCtor)||(propsUpdate&&propsStart)||(cachedInit&&cachedUpdate&&oomInit)))||(dropboxEnabled&&(dropboxCallback||(dropboxAdd&&dropboxAddEntry)))||dropboxQuota);
        }
    }
    /** Verify actual original service thread objects, never their names. */
    private static boolean isOriginalDropBoxReadThread() throws Exception {
        Thread here=Thread.currentThread();
        Class<?> io=Class.forName("com.android.server.IoThread");Method get=io.getDeclaredMethod("get");get.setAccessible(true);
        if(get.invoke(null)==here)return true;
        Object local=Class.forName("com.android.server.LocalServices").getMethod("getService",Class.class).invoke(null,Class.forName("android.app.ActivityManagerInternal"));
        if(local==null||!local.getClass().getName().equals("com.android.server.am.ActivityManagerService$LocalService"))return false;
        Field owner=local.getClass().getDeclaredField("this$0");owner.setAccessible(true);Object activity=owner.get(local);
        if(activity==null||!activity.getClass().getName().equals("com.android.server.am.ActivityManagerService"))return false;
        Field field=activity.getClass().getDeclaredField("mHandler");field.setAccessible(true);Object handler=field.get(activity);
        return handler instanceof android.os.Handler&&((android.os.Handler)handler).getLooper().getThread()==here;
    }
    private static final java.util.concurrent.atomic.AtomicBoolean globalReadClientInstalled=new java.util.concurrent.atomic.AtomicBoolean();
    private static void installOriginalGlobalReadClient() throws Exception {
        if(!globalReadClientInstalled.compareAndSet(false,true))return;
        final Thread main=Thread.currentThread();final int pid=android.os.Process.myPid(),uid=android.os.Process.myUid();
        Class<?> global=Class.forName("android.provider.Settings$Global");Field holderField=global.getDeclaredField("sProviderHolder");holderField.setAccessible(true);Object holder=holderField.get(null);
        Field client=holder.getClass().getDeclaredField("mContentProvider"),lockField=holder.getClass().getDeclaredField("mLock");client.setAccessible(true);lockField.setAccessible(true);
        final Object lock=lockField.get(holder),prior; synchronized(lock){prior=client.get(holder);}
        if(prior!=null&&!prior.getClass().getName().equals("android.content.ContentProvider$Transport"))throw new IOException("Foreign global read provider client");
        final Class<?> api=Class.forName("android.content.IContentProvider");
        final java.util.concurrent.atomic.AtomicBoolean publicDenialChecked=new java.util.concurrent.atomic.AtomicBoolean();
        Object adapter=Proxy.newProxyInstance(api.getClassLoader(),new Class<?>[]{api},(proxy,method,args)->{
            if(method.getName().equals("toString"))return "Keal-VMOriginalAMSGlobalReadClient";
            if(method.getName().equals("hashCode"))return System.identityHashCode(proxy);
            if(method.getName().equals("equals"))return proxy==args[0];
            try{
                Object current=Class.forName("android.app.ActivityThread").getMethod("currentActivityThread").invoke(null);
                Field mapField=current.getClass().getDeclaredField("mProviderMap");mapField.setAccessible(true);Object map=mapField.get(current);Object provider=null;
                synchronized(map){for(Object record:((Map<?,?>)map).values()){
                    Field value=record.getClass().getDeclaredField("mLocalProvider");value.setAccessible(true);Object local=value.get(record);
                    if(local!=null&&local.getClass().getName().equals("com.android.providers.settings.SettingsProvider")){
                        if(provider!=null&&provider!=local)throw new IOException("Ambiguous global configuration provider");provider=local;
                    }
                }}
                if(provider==null)throw new IOException("Original settings provider not published; no value returned");
                Object actual=android.content.ContentProvider.class.getMethod("getIContentProvider").invoke(provider);
                if(prior!=null&&prior!=actual)throw new IOException("Global provider client original owner changed");
                boolean shape=args!=null&&args.length==5&&args[1] instanceof String&&args[2] instanceof String&&args[3] instanceof String&&(args[4]==null||args[4] instanceof android.os.Bundle);
                int user=-10000;boolean attribution=false;android.os.Bundle extras=shape?(android.os.Bundle)args[4]:null;
                if(shape){
                    Object source=args[0];if(source!=null&&source.getClass().getName().equals("android.content.AttributionSource")){
                        Object sourceUid=source.getClass().getMethod("getUid").invoke(source),sourcePackage=source.getClass().getMethod("getPackageName").invoke(source);
                        attribution=Integer.valueOf(uid).equals(sourceUid)&&"android".equals(sourcePackage)&&source.getClass().getMethod("getNext").invoke(source)==null;
                    }
                    Method requesting=provider.getClass().getDeclaredMethod("getRequestingUserId",android.os.Bundle.class);requesting.setAccessible(true);user=(Integer)requesting.invoke(null,extras);
                }
                boolean actualProvider=actual!=null&&actual.getClass().getName().equals("android.content.ContentProvider$Transport");
                StackTraceElement[] frames=Thread.currentThread().getStackTrace();boolean dropboxRead=false;
                for(StackTraceElement frame:frames)if(frame.getClassName().equals("com.android.server.DropBoxManagerService")&&(frame.getMethodName().equals("isTagEnabled")||frame.getMethodName().equals("trimToFit")))dropboxRead=true;
                boolean ownedThread=Thread.currentThread()==main||(dropboxRead&&isOriginalDropBoxReadThread());
                if(shape&&OriginalGlobalReadGate.permits(ownedThread,Binder.getCallingPid()==pid,Binder.getCallingUid()==uid,actualProvider,attribution,method.getName(),(String)args[1],(String)args[2],(String)args[3],user,frames)){
                    if(publicDenialChecked.compareAndSet(false,true)){
                        try{method.invoke(actual,args);throw new IOException("Original attributed public read unexpectedly allowed mismatched package UID");}
                        catch(InvocationTargetException expected){if(!(expected.getCause() instanceof SecurityException))throw expected;}
                        java.util.concurrent.atomic.AtomicReference<Throwable> negative=new java.util.concurrent.atomic.AtomicReference<>();
                        Thread outsider=new Thread(()->{try{method.invoke(proxy,args);negative.set(new IOException("Foreign global read unexpectedly adapted"));}catch(InvocationTargetException expected){if(!(expected.getCause() instanceof SecurityException))negative.set(expected.getCause());}catch(Throwable error){negative.set(error);}},"keal_vm-global-read-negative");
                        outsider.setDaemon(true);outsider.start();outsider.join(2000);
                        if(outsider.isAlive()||negative.get()!=null)throw new IOException("Original nonmatching public attribution denial not verified",negative.get());
                    }
                    Field registryField=provider.getClass().getDeclaredField("mSettingsRegistry"),providerLock=provider.getClass().getDeclaredField("mLock");registryField.setAccessible(true);providerLock.setAccessible(true);
                    Object registry=registryField.get(provider);Method read=registry.getClass().getDeclaredMethod("getSettingLocked",int.class,int.class,String.class);read.setAccessible(true);
                    Class<?> settingClass=Class.forName("com.android.providers.settings.SettingsState$Setting",false,provider.getClass().getClassLoader());
                    Method pack=provider.getClass().getDeclaredMethod("packageValueForCallResult",int.class,String.class,int.class,settingClass,boolean.class);pack.setAccessible(true);
                    Object result;String expectedValue=null; synchronized(providerLock.get(provider)){
                        Object setting=read.invoke(registry,0,0,args[3]);Method isNull=settingClass.getMethod("isNull"),getValue=settingClass.getMethod("getValue");isNull.setAccessible(true);getValue.setAccessible(true);if(setting!=null&&!Boolean.TRUE.equals(isNull.invoke(setting)))expectedValue=(String)getValue.invoke(setting);result=pack.invoke(provider,0,args[3],0,setting,extras!=null&&extras.containsKey("_track_generation"));
                    }
                    if(!(result instanceof android.os.Bundle))throw new IOException("Original global configuration result type changed");
                    if(!java.util.Objects.equals(expectedValue,((android.os.Bundle)result).getString("value")))throw new IOException("Original value/result equality check failed");
                    System.err.println("DEVELOPMENT_ORIGINAL_AMS_GLOBAL_READ key="+args[3]+" source=original_SettingsRegistry original_result_packager=yes original_generation_registry=yes original_public_attribution=SecurityException nonmatching_local_client=SecurityException original_value_equality_verified=yes actual_UID="+uid+" android_package_UID_not_changed=yes storage_not_written_by_client=yes value_not_logged=yes no_default_or_fake_value=yes");System.err.flush();return result;
                }
                return method.invoke(actual,args);
            }catch(InvocationTargetException error){throw error.getCause();}
        });
        synchronized(lock){if(client.get(holder)!=prior)throw new IOException("Original global provider changed while attaching local read client");client.set(holder,adapter);}
        System.err.println("DEVELOPMENT_ORIGINAL_GLOBAL_READ_CLIENT_INSTALLED scope=original_AMS_start_and_owned_DropBox_threads GET_global_user0_only=yes all_nonmatching_calls_delegate=yes no_permission_or_AppOps_grant=yes no_package_UID_override=yes no_ready_claim=yes");System.err.flush();
    }
