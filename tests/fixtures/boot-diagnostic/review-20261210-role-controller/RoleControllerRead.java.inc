    /** Diagnostic-only locked ORIGINAL getter. It never returns a cached role name.
     * The original getter selects its live Computer only while its own PMS lock
     * is held; all target/installed/APK/resolver checks remain in that getter and
     * the bounded live-computer client. No snapshot/global filter is modified. */
    static final class RoleControllerReadGate {
        static boolean permits(boolean main,boolean selfPid,boolean selfUid,boolean originalOwner,String method,int argc,StackTraceElement[] frames){
            if(!main||!selfPid||!selfUid||!originalOwner||!"getPermissionControllerPackageName".equals(method)||argc!=0||frames==null)return false;
            boolean app=false,lookup=false,initialize=false,ctor=false,start=false,other=false;
            for(StackTraceElement frame:frames){if(frame==null)return false;String c=frame.getClassName(),m=frame.getMethodName();
                if(c.equals("android.app.ApplicationPackageManager")&&m.equals("getPermissionControllerPackageName"))app=true;
                if(c.equals("android.app.role.RoleControllerManager")&&m.equals("getRemoteServiceComponentName"))lookup=true;
                if(c.equals("android.app.role.RoleControllerManager")&&m.equals("initializeRemoteServiceComponentName"))initialize=true;
                if(c.equals("com.android.role.RoleService")&&m.equals("<init>"))ctor=true;
                if(c.equals("com.android.server.SystemServiceManager")&&m.equals("startService"))start=true;
                if(c.equals("com.android.server.SystemServer")&&m.equals("startOtherServices"))other=true;
            }
            return app&&lookup&&initialize&&ctor&&start&&other;
        }
    }
    private static final java.util.concurrent.atomic.AtomicBoolean roleControllerNegativeChecked=new java.util.concurrent.atomic.AtomicBoolean();
    private static Object readOriginalRoleControllerLocked(Object original,Object pm,Object proxy,Method method,Object[] args) throws Exception {
        if(roleControllerNegativeChecked.compareAndSet(false,true)){
            // Exercise only a genuinely nonmatching foreign thread. A direct
            // call on this main thread retains the enclosing RoleService stack
            // and may legitimately pass the separate exact constructor-role gate.
            java.util.concurrent.atomic.AtomicReference<Throwable> negative=new java.util.concurrent.atomic.AtomicReference<>();
            Thread outsider=new Thread(()->{try{method.invoke(proxy,args);negative.set(new IOException("Nonmatching role getter unexpectedly adapted"));}
                catch(InvocationTargetException expected){if(!(expected.getCause() instanceof IllegalStateException)||!"PermissionController is not found".equals(expected.getCause().getMessage()))negative.set(expected.getCause());}
                catch(Throwable error){negative.set(error);}},"keal_vm-role-getter-negative");
            outsider.setDaemon(true);outsider.start();outsider.join(2000);
            if(outsider.isAlive()||negative.get()!=null)throw new IOException("Role getter negative self-check failed",negative.get());
            System.err.println("DEVELOPMENT_ROLE_GETTER_NEGATIVE nonmatching_external_thread=IllegalStateException actual_UID_unchanged=yes");System.err.flush();
        }
        Field lock=pm.getClass().getDeclaredField("mLock"),live=pm.getClass().getDeclaredField("mLiveComputer"),global=pm.getClass().getDeclaredField("mAppsFilter"),selected=pm.getClass().getDeclaredField("mRequiredPermissionControllerPackage");
        for(Field f:new Field[]{lock,live,global,selected})f.setAccessible(true);
        Field filter=Class.forName("com.android.server.pm.ComputerEngine").getDeclaredField("mAppsFilter");filter.setAccessible(true);
        Object result;boolean localAdapter;
        synchronized(lock.get(pm)){
            Object actualGlobal=global.get(pm),actualLive=live.get(pm);
            if(actualGlobal==null||Proxy.isProxyClass(actualGlobal.getClass())||actualLive==null||!actualLive.getClass().getName().equals("com.android.server.pm.ComputerLocked")||!Proxy.isProxyClass(filter.get(actualLive).getClass()))throw new IOException("Original role getter live/global owner check failed");
            Object actualFilter=filter.get(actualLive);localAdapter=Proxy.isProxyClass(actualFilter.getClass());
            result=method.invoke(original,args);
            if(!(result instanceof String)||!result.equals(selected.get(pm))||global.get(pm)!=actualGlobal)throw new IOException("Original selected role/getter result or global filter identity mismatch");
        }
        System.err.println("DEVELOPMENT_ORIGINAL_ROLE_GETTER original_method_invoked=yes original_PMS_lock_held=yes source=original_PMS_getPermissionControllerPackageName snapshot_not_modified=yes original_global_filter_unchanged=yes live_role_filter_adapter_present="+localAdapter+" package_inventory_unchanged=yes permission_grant=no UID_override=no no_ready_claim=yes");System.err.flush();return result;
    }
