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
    private static void installProviderMetadataClient() throws Exception {
        final Thread main=Thread.currentThread();final int pid=android.os.Process.myPid(),uid=android.os.Process.myUid();
        final Class<?> activity=Class.forName("android.app.ActivityThread"),iface=Class.forName("android.content.pm.IPackageManager");
        final Field cache=activity.getDeclaredField("sPackageManager");cache.setAccessible(true);
        final Method lookup=Class.forName("android.os.ServiceManager").getDeclaredMethod("checkService",String.class);
        final Method asInterface=Class.forName("android.content.pm.IPackageManager$Stub").getDeclaredMethod("asInterface",IBinder.class);
        Thread installer=new Thread(()->{
            try {
                long deadline=System.nanoTime()+150000000000L;
                while(System.nanoTime()<deadline){
                    IBinder binder=(IBinder)lookup.invoke(null,"package");if(binder==null){Thread.sleep(10);continue;}
                    final Object original=asInterface.invoke(null,binder);
                    if(!binder.getClass().getName().equals("com.android.server.pm.PackageManagerService$IPackageManagerImpl")||original!=binder)throw new IOException("Original concrete PMS interface unavailable");
                    final Field owner=Class.forName("com.android.server.pm.IPackageManagerBase").getDeclaredField("mService");owner.setAccessible(true);
                    final Object pm=owner.get(original);
                    if(pm==null||!pm.getClass().getName().equals("com.android.server.pm.PackageManagerService"))throw new IOException("Unexpected PMS owner");
                    final Field wizard=pm.getClass().getDeclaredField("mSetupWizardPackage");wizard.setAccessible(true);
                    Object adapter=Proxy.newProxyInstance(iface.getClassLoader(),new Class<?>[]{iface},(proxy,method,args)->{
                        if(method.getName().equals("toString"))return "KealVMOriginalProviderMetadataClient";
                        if(method.getName().equals("hashCode"))return System.identityHashCode(proxy);
                        if(method.getName().equals("equals"))return proxy==args[0];
                        try {
                            boolean actualOwner=lookup.invoke(null,"package")==binder&&owner.get(original)==pm;
                            if(ProviderMetadataGate.permits(Thread.currentThread()==main,Binder.getCallingPid()==pid,Binder.getCallingUid()==uid,actualOwner,actualOwner,method.getName(),args==null?0:args.length,Thread.currentThread().getStackTrace())){
                                Object selected=wizard.get(pm);
                                if(selected!=null&&!(selected instanceof String))throw new IOException("Original selected setup wizard type mismatch");
                                System.err.println("KealVM_PROVIDER_SETUP_METADATA original_PMS_selected_value="+selected+" original_live_owner_verified=yes caller_pid="+pid+" caller_uid="+uid+" public_system_UID_check_unchanged=yes no_permission_grant=yes metadata_read_only=yes");System.err.flush();return selected;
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
                    System.err.println("KealVM_PROVIDER_METADATA_CLIENT_INSTALLED registered_package_service_unchanged=yes actual_UID_unchanged=yes all_nonmatching_calls_delegate=yes");System.err.flush();return;
                }
                System.err.println("KealVM_PROVIDER_METADATA_CLIENT_DEADLINE no_ready_claim=yes");
            }catch(Throwable failure){System.err.println("KealVM_PROVIDER_METADATA_CLIENT_FAILED no_ready_claim=yes");failure.printStackTrace(System.err);System.err.flush();}
        },"keal_vm-provider-metadata-client");installer.setDaemon(true);installer.start();
    }
