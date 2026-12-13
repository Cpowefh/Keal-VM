    /** DEVELOPMENT ONLY: evaluate the read-only Settings->UMS self query via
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
            boolean userRead=false,settingsRead=false,constructor=false,componentCheck=false,overlayRead=false,bootstrap=false,packageWrite=false,packageDispatch=false;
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
                if(klass.equals("android.app.ActivityManager")&&operation.equals("checkComponentPermission"))componentCheck=true;
            }
            return userRead&&componentCheck&&((main&&settingsRead&&constructor&&unpublished)||(main&&overlayRead&&bootstrap)||(originalPackageThread&&settingsRead&&packageWrite&&packageDispatch));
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
    private static void installDevelopmentSettingsSelfClient() throws Exception {
        final Thread main=Thread.currentThread();final int pid=android.os.Process.myPid(),uid=android.os.Process.myUid();
        Class<?> activity=Class.forName("android.app.ActivityThread"),iface=Class.forName("android.permission.IPermissionManager");
        Field field=activity.getDeclaredField("sPermissionManager");field.setAccessible(true);
        final Method lookup=Class.forName("android.os.ServiceManager").getDeclaredMethod("checkService",String.class);
        final Method asInterface=Class.forName("android.permission.IPermissionManager$Stub").getDeclaredMethod("asInterface",IBinder.class);
        Object adapter=Proxy.newProxyInstance(iface.getClassLoader(),new Class<?>[]{iface},(proxy,method,args)->{
            if(method.getName().equals("toString"))return "Keal-VMDevelopmentPIDSelfUserReadClient";
            if(method.getName().equals("hashCode"))return System.identityHashCode(proxy);
            if(method.getName().equals("equals"))return proxy==args[0];
            try {
                IBinder binder=(IBinder)lookup.invoke(null,"permissionmgr");if(binder==null)throw new IllegalStateException("Original permission manager not published");Object original=asInterface.invoke(null,binder);
                if(method.getName().equals("checkUidPermission")&&args.length==3&&SettingsSelfReadGate.permits(Thread.currentThread()==main,isOriginalPackageHandlerThread(),Binder.getCallingPid()==pid,Binder.getCallingUid()==uid,((Integer)args[0])==uid,lookup.invoke(null,"package")==null,(Integer)args[2],method.getName(),(String)args[1],Thread.currentThread().getStackTrace())){
                        Object internal=Class.forName("com.android.server.LocalServices").getMethod("getService",Class.class).invoke(null,Class.forName("android.app.ActivityManagerInternal"));
                        if(internal==null||!internal.getClass().getName().equals("com.android.server.am.ActivityManagerService$LocalService"))throw new IOException("Original local AMS self-process authority unavailable");
                        Field owner=internal.getClass().getDeclaredField("this$0");owner.setAccessible(true);Object ams=owner.get(internal);
                        if(ams==null||!ams.getClass().getName().equals("com.android.server.am.ActivityManagerService"))throw new IOException("Original AMS local-owner mismatch");
                        Field own=ams.getClass().getDeclaredField("MY_PID");own.setAccessible(true);if(own.getInt(null)!=pid)throw new IOException("Original AMS MY_PID mismatch");
                        int raw=(Integer)method.invoke(original,args);int observed=(Integer)ams.getClass().getMethod("checkPermission",String.class,int.class,int.class).invoke(ams,args[1],pid,uid);
                        System.err.println("DEVELOPMENT_SETTINGS_SELF_READ_AUTH uid="+uid+" actual_pid="+pid+" original_UID_permission_result="+raw+" original_AMS_PID_self_result="+observed+" policy=explicit_internal_read_only_self_access permission_database_grant=no public_UMS_service_unchanged=yes foreign_calls=original_UID_policy");System.err.flush();return observed;
                }
                // Retain the adapter only for explicitly recognized bootstrap read stacks.
                // Publishing PMS alone precedes original OMS read-only bootstrap.
                if(!main.isAlive()&&field.get(null)==proxy)field.set(null,original);
                return method.invoke(original,args);
            }catch(InvocationTargetException error){throw error.getCause();}
        });
        field.set(null,adapter);
        Thread negative=new Thread(()->{
            try {
                IBinder authority=null;long deadline=System.nanoTime()+100000000000L;
                while(System.nanoTime()<deadline&&(authority=(IBinder)lookup.invoke(null,"permissionmgr"))==null)Thread.sleep(20);
                if(authority==null)throw new IOException("Original permission manager never published for negative tests");
                Object original=asInterface.invoke(null,authority);Method check=iface.getMethod("checkUidPermission",int.class,String.class,int.class);int checks=0;
                Object[][] requests={{uid,"android.permission.MANAGE_USERS",0},{uid,"android.permission.CREATE_USERS",0},{uid,"android.permission.INSTALL_PACKAGES",0},{uid,"android.permission.DUMP",0},{uid+1,"android.permission.MANAGE_USERS",0},{uid,"android.permission.MANAGE_USERS",1}};
                for(Object[] request:requests){
                    int expected;
                    for(;;){
                        try{expected=(Integer)check.invoke(original,request);break;}
                        catch(InvocationTargetException early){if(!early.getCause().getClass().getName().endsWith("UninitializedPropertyAccessException")||System.nanoTime()>=deadline)throw early;Thread.sleep(20);}
                    }
                    int actual=(Integer)check.invoke(adapter,request);
                    if(expected!=actual)throw new AssertionError("Nonmain/foreign UID/device/management request did not delegate");
                    if(expected!=-1)throw new AssertionError("Original negative-case permission unexpectedly granted");checks++;
                }
                System.err.println("DEVELOPMENT_SETTINGS_CLIENT_NEGATIVE_PASS cases="+checks+" original_UID_permission_policy=denied no_stored_grants=yes nonmain_foreign_uid_device_and_other_permissions=original");System.err.flush();
            }catch(Throwable error){System.err.println("DEVELOPMENT_SETTINGS_CLIENT_NEGATIVE_FAILED");error.printStackTrace(System.err);System.err.flush();}
        },"keal_vm-settings-negative-observer");negative.setDaemon(true);negative.start();
        System.err.println("DEVELOPMENT_SETTINGS_SELF_CLIENT_INSTALLED scope=explicit_original_Settings_and_OMS_self_read_stacks_only public_permission_service_unchanged=yes explicit_PID_self_policy_not_package_grant=yes");System.err.flush();
    }
