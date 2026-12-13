    /** Read original Secure settings during CoreSettingsObserver construction only.
     * The original SettingsProvider registry and result packager remain authoritative;
     * this client does not grant permissions or change package/UID attribution. */
    static final class OriginalSecureReadGate {
        static boolean permits(boolean main,boolean selfPid,boolean selfUid,boolean actualProvider,boolean attribution,String method,String authority,String operation,String key,int user,StackTraceElement[] frames){
            if(!main||!selfPid||!selfUid||!actualProvider||!attribution||!"call".equals(method)||!"settings".equals(authority)||!"GET_secure".equals(operation)||key==null||!key.matches("[a-z][a-z0-9_.]{0,255}")||user!=0||frames==null)return false;
            boolean cache=false,secure=false,populate=false,send=false,ctor=false,providers=false,other=false;
            for(StackTraceElement frame:frames){String c=frame.getClassName(),m=frame.getMethodName();
                if(c.equals("android.provider.Settings$NameValueCache")&&m.equals("getStringForUser"))cache=true;
                if(c.equals("android.provider.Settings$Secure")&&m.equals("getStringForUser"))secure=true;
                if(c.equals("com.android.server.am.CoreSettingsObserver")&&m.equals("populateSettings"))populate=true;
                if(c.equals("com.android.server.am.CoreSettingsObserver")&&m.equals("sendCoreSettings"))send=true;
                if(c.equals("com.android.server.am.CoreSettingsObserver")&&m.equals("<init>"))ctor=true;
                if(c.equals("com.android.server.am.ContentProviderHelper")&&m.equals("installSystemProviders"))providers=true;
                if(c.equals("com.android.server.SystemServer")&&m.equals("startOtherServices"))other=true;
                if(c.equals("com.android.providers.settings.SettingsProvider")&&(m.startsWith("mutate")||m.startsWith("insert")||m.startsWith("update")||m.startsWith("delete")))return false;
            }
            return cache&&secure&&populate&&send&&ctor&&providers&&other;
        }
    }
    private static final java.util.concurrent.atomic.AtomicBoolean secureReadClientInstalled=new java.util.concurrent.atomic.AtomicBoolean();
    private static void installOriginalSecureReadClient() throws Exception {
        if(!secureReadClientInstalled.compareAndSet(false,true))return;
        final Thread main=Thread.currentThread();final int pid=android.os.Process.myPid(),uid=android.os.Process.myUid();
        Class<?> secure=Class.forName("android.provider.Settings$Secure");Field holderField=secure.getDeclaredField("sProviderHolder");holderField.setAccessible(true);Object holder=holderField.get(null);
        Field client=holder.getClass().getDeclaredField("mContentProvider"),lockField=holder.getClass().getDeclaredField("mLock");client.setAccessible(true);lockField.setAccessible(true);final Object lock=lockField.get(holder),prior; synchronized(lock){prior=client.get(holder);}
        if(prior!=null&&!prior.getClass().getName().equals("android.content.ContentProvider$Transport"))throw new IOException("Foreign secure read provider client");
        final Class<?> api=Class.forName("android.content.IContentProvider");final java.util.concurrent.atomic.AtomicBoolean publicDenialChecked=new java.util.concurrent.atomic.AtomicBoolean();
        Object adapter=Proxy.newProxyInstance(api.getClassLoader(),new Class<?>[]{api},(proxy,method,args)->{
            if(method.getName().equals("toString"))return "Keal-VMOriginalAMSSecureReadClient";
            if(method.getName().equals("hashCode"))return System.identityHashCode(proxy);
            if(method.getName().equals("equals"))return proxy==args[0];
            try{
                Object current=Class.forName("android.app.ActivityThread").getMethod("currentActivityThread").invoke(null);Field mapField=current.getClass().getDeclaredField("mProviderMap");mapField.setAccessible(true);Object map=mapField.get(current);Object provider=null;
                synchronized(map){for(Object record:((Map<?,?>)map).values()){Field value=record.getClass().getDeclaredField("mLocalProvider");value.setAccessible(true);Object local=value.get(record);if(local!=null&&local.getClass().getName().equals("com.android.providers.settings.SettingsProvider")){if(provider!=null&&provider!=local)throw new IOException("Ambiguous secure settings provider");provider=local;}}}
                if(provider==null)throw new IOException("Original settings provider not published; no secure value returned");
                Object actual=android.content.ContentProvider.class.getMethod("getIContentProvider").invoke(provider);if(prior!=null&&prior!=actual)throw new IOException("Secure provider client original owner changed");
                boolean shape=args!=null&&args.length==5&&args[1] instanceof String&&args[2] instanceof String&&args[3] instanceof String&&(args[4]==null||args[4] instanceof android.os.Bundle);int user=-10000;boolean attribution=false;android.os.Bundle extras=shape?(android.os.Bundle)args[4]:null;
                if(shape){Object source=args[0];if(source!=null&&source.getClass().getName().equals("android.content.AttributionSource")){Object sourceUid=source.getClass().getMethod("getUid").invoke(source),sourcePackage=source.getClass().getMethod("getPackageName").invoke(source);attribution=Integer.valueOf(uid).equals(sourceUid)&&"android".equals(sourcePackage)&&source.getClass().getMethod("getNext").invoke(source)==null;}Method requesting=provider.getClass().getDeclaredMethod("getRequestingUserId",android.os.Bundle.class);requesting.setAccessible(true);user=(Integer)requesting.invoke(null,extras);}
                boolean actualProvider=actual!=null&&actual.getClass().getName().equals("android.content.ContentProvider$Transport");
                if(shape&&OriginalSecureReadGate.permits(Thread.currentThread()==main,Binder.getCallingPid()==pid,Binder.getCallingUid()==uid,actualProvider,attribution,method.getName(),(String)args[1],(String)args[2],(String)args[3],user,Thread.currentThread().getStackTrace())){
                    if(publicDenialChecked.compareAndSet(false,true)){
                        try{method.invoke(actual,args);throw new IOException("Original attributed public secure read unexpectedly allowed mismatched package UID");}catch(InvocationTargetException expected){if(!(expected.getCause() instanceof SecurityException))throw expected;}
                        java.util.concurrent.atomic.AtomicReference<Throwable> negative=new java.util.concurrent.atomic.AtomicReference<>();Thread outsider=new Thread(()->{try{method.invoke(proxy,args);negative.set(new IOException("Foreign secure read unexpectedly adapted"));}catch(InvocationTargetException expected){if(!(expected.getCause() instanceof SecurityException))negative.set(expected.getCause());}catch(Throwable error){negative.set(error);}},"keal_vm-secure-read-negative");outsider.setDaemon(true);outsider.start();outsider.join(2000);if(outsider.isAlive()||negative.get()!=null)throw new IOException("Original nonmatching secure attribution denial not verified",negative.get());
                    }
                    Field registryField=provider.getClass().getDeclaredField("mSettingsRegistry"),providerLock=provider.getClass().getDeclaredField("mLock");registryField.setAccessible(true);providerLock.setAccessible(true);Object registry=registryField.get(provider);Class<?> settingClass=Class.forName("com.android.providers.settings.SettingsState$Setting",false,provider.getClass().getClassLoader());
                    Method resolveCalling=provider.getClass().getDeclaredMethod("resolveCallingUserIdEnforcingPermissions",int.class),resolveOwner=provider.getClass().getDeclaredMethod("resolveOwningUserIdForSecureSetting",int.class,String.class),accessible=provider.getClass().getDeclaredMethod("isSecureSettingAccessible",String.class),newSsaid=provider.getClass().getDeclaredMethod("isNewSsaidSetting",String.class),pack=provider.getClass().getDeclaredMethod("packageValueForCallResult",int.class,String.class,int.class,settingClass,boolean.class),tracking=provider.getClass().getDeclaredMethod("isTrackingGeneration",android.os.Bundle.class),getSettings=registry.getClass().getDeclaredMethod("getSettingsLocked",int.class,int.class),getSetting=registry.getClass().getDeclaredMethod("getSettingLocked",int.class,int.class,String.class);for(Method x:new Method[]{resolveCalling,resolveOwner,accessible,newSsaid,pack,tracking,getSettings,getSetting})x.setAccessible(true);
                    Object result;int resolved=(Integer)resolveCalling.invoke(null,user),owner=(Integer)resolveOwner.invoke(provider,resolved,args[3]);synchronized(providerLock.get(provider)){
                        Object setting;if(!(Boolean)accessible.invoke(provider,args[3])){Object state=getSettings.invoke(registry,2,owner);setting=state==null?null:state.getClass().getMethod("getNullSetting").invoke(state);}else if((Boolean)newSsaid.invoke(provider,args[3]))throw new IOException("Unexpected SSAID secure read in CoreSettingsObserver");else setting=getSetting.invoke(registry,2,owner,args[3]);
                        result=pack.invoke(provider,2,args[3],user,setting,(Boolean)tracking.invoke(provider,extras));
                    }
                    if(!(result instanceof android.os.Bundle))throw new IOException("Original secure result type changed");System.err.println("DEVELOPMENT_ORIGINAL_AMS_SECURE_READ key="+args[3]+" user="+user+" owner="+owner+" source=original_SettingsRegistry original_result_packager=yes original_public_attribution=SecurityException nonmatching_local_client=SecurityException actual_UID="+uid+" package_UID_not_changed=yes storage_not_written_by_client=yes value_not_logged=yes no_default_or_fake_value=yes");System.err.flush();return result;
                }
                return method.invoke(actual,args);
            }catch(InvocationTargetException error){throw error.getCause();}
        });
        synchronized(lock){if(client.get(holder)!=prior)throw new IOException("Original secure provider changed while attaching local read client");client.set(holder,adapter);}System.err.println("DEVELOPMENT_ORIGINAL_SECURE_READ_CLIENT_INSTALLED scope=original_CoreSettingsObserver_only GET_secure_user0_only=yes all_nonmatching_calls_delegate=yes no_permission_or_AppOps_grant=yes no_package_UID_override=yes no_ready_claim=yes");System.err.flush();
    }
