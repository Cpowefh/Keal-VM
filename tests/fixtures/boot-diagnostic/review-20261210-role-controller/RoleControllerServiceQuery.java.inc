    /** Exact local IPackageManager exception for RoleController's service
     * resolver. The returned ResolveInfo objects come from the original live
     * PMS component resolver; no component, package, UID, permission or result
     * object is invented. Only the selected installed PermissionController's
     * declared RoleControllerService is exposed to this constructor call. */
    static final class RoleControllerServiceQueryGate {
        static boolean permits(boolean main,boolean selfPid,boolean selfUid,boolean originalOwner,String method,String action,long flags,int user,StackTraceElement[] frames){
            if(!main||!selfPid||!selfUid||!originalOwner||action==null||!action.equals("android.app.role.RoleControllerService")||user!=0||flags!=0||frames==null||!"resolveService".equals(method))return false;
            boolean packageApi=false,lookup=false,initialize=false,roleCtor=false,serviceStart=false,systemStart=false;
            for(StackTraceElement frame:frames){if(frame==null)return false;String c=frame.getClassName(),m=frame.getMethodName();
                if(c.equals("android.app.ApplicationPackageManager")&&m.equals("resolveServiceAsUser"))packageApi=true;
                if(c.equals("android.app.role.RoleControllerManager")&&m.equals("getRemoteServiceComponentName"))lookup=true;
                if(c.equals("android.app.role.RoleControllerManager")&&m.equals("initializeRemoteServiceComponentName"))initialize=true;
                if(c.equals("com.android.role.RoleService")&&m.equals("<init>"))roleCtor=true;
                if(c.equals("com.android.server.SystemServiceManager")&&m.equals("startService"))serviceStart=true;
                if(c.equals("com.android.server.SystemServer")&&m.equals("startOtherServices"))systemStart=true;
            }
            return packageApi&&lookup&&initialize&&roleCtor&&serviceStart&&systemStart;
        }
    }
    private static Object resolveOriginalRoleControllerService(Object pm,Method requestedMethod,Object[] args) throws Exception {
        if(pm==null||!pm.getClass().getName().equals("com.android.server.pm.PackageManagerService")||args==null||args.length!=4||!(args[0] instanceof android.content.Intent)||!(args[2] instanceof Long)||!(args[3] instanceof Integer))throw new IOException("Unexpected RoleController IPackageManager query shape");
        android.content.Intent intent=(android.content.Intent)args[0];String resolvedType=(String)args[1];long flags=((Long)args[2]).longValue();int user=((Integer)args[3]).intValue();
        if(!"android.app.role.RoleControllerService".equals(intent.getAction())||intent.getPackage()==null||user!=0||flags!=0)throw new IOException("RoleController query inputs changed");
        Field selectedField=pm.getClass().getDeclaredField("mRequiredPermissionControllerPackage"),packagesField=pm.getClass().getDeclaredField("mPackages"),liveField=pm.getClass().getDeclaredField("mLiveComputer"),resolverField=Class.forName("com.android.server.pm.ComputerEngine").getDeclaredField("mComponentResolver");
        for(Field f:new Field[]{selectedField,packagesField,liveField,resolverField})f.setAccessible(true);
        Object live=liveField.get(pm);if(live==null||!live.getClass().getName().equals("com.android.server.pm.ComputerLocked"))throw new IOException("Original live Computer unavailable for RoleController resolution");
        Object selected=selectedField.get(pm);if(!(selected instanceof String)||((String)selected).isEmpty())throw new IOException("Original PMS has no selected permission-controller package");String selectedName=(String)selected;if(!selectedName.equals(intent.getPackage()))throw new IOException("RoleController requested package differs from original PMS selected role");
        Method query=Class.forName("com.android.server.pm.resolution.ComponentResolverApi").getDeclaredMethod("queryServices",Class.forName("com.android.server.pm.Computer"),android.content.Intent.class,String.class,long.class,int.class);query.setAccessible(true);
        Object resolver=resolverField.get(live);List<?> raw=(List<?>)query.invoke(resolver,live,intent,resolvedType,flags,user);if(raw==null)throw new IOException("Original ComponentResolver returned null service list");
        Class<?> computer=Class.forName("com.android.server.pm.Computer"),stateType=Class.forName("com.android.server.pm.pkg.PackageStateInternal");Method stateMethod=computer.getMethod("getPackageStateInternal",String.class),getPkg=stateType.getMethod("getPkg");
        Object state=stateMethod.invoke(live,selectedName);if(state==null)throw new IOException("Original selected permission-controller package state missing");Object parsed=getPkg.invoke(state);if(parsed==null)throw new IOException("Original selected permission-controller has no parsed package");
        if(((Map<?,?>)packagesField.get(pm)).get(selectedName)!=parsed)throw new IOException("Original PMS selected package object identity mismatch");
        Object userState=state.getClass().getMethod("getUserStateOrDefault",int.class).invoke(state,0);if(!Boolean.TRUE.equals(userState.getClass().getMethod("isInstalled").invoke(userState)))throw new IOException("Original selected permission-controller is not installed for user 0");
        File root=new File(System.getenv("KEAL_VM_GUEST_ROOT")).getCanonicalFile();List<Object> matches=new ArrayList<>();String sourceHash=null;
        for(Object item:raw){if(!(item instanceof android.content.pm.ResolveInfo))continue;android.content.pm.ResolveInfo ri=(android.content.pm.ResolveInfo)item;android.content.pm.ServiceInfo si=ri.serviceInfo;
            if(si==null||!selectedName.equals(si.packageName)||si.applicationInfo==null)continue;
            File source=new File(si.applicationInfo.sourceDir).getCanonicalFile();if(!source.getPath().startsWith(root.getCanonicalPath()+File.separator)||!source.isFile()||Files.isSymbolicLink(source.toPath()))throw new IOException("Original RoleController service APK outside guest root");
            sourceHash=hash(source);if(!sourceHash.equals("37ad5d033b59686b5a620ebcb2963fd8a9e1e40f37e231c1f6aeb6486ff327e8"))throw new IOException("Original permission-controller APK identity mismatch");
            matches.add(ri);
        }
        if(matches.isEmpty())return requestedMethod.invoke(pm,args);
        System.err.println("DEVELOPMENT_ORIGINAL_ROLE_SERVICE_QUERY original_IPackageManager_method="+requestedMethod.getName()+" source=original_ComponentResolver_queryServices selected_package="+selectedName+" original_PMS_package_object_identity=yes installed_user0=yes original_service_interface=android.app.role.RoleControllerService original_resolver_result_count="+raw.size()+" selected_service_result_count="+matches.size()+" source_sha256="+sourceHash+" actual_UID="+android.os.Process.myUid()+" no_package_or_component_invented=yes no_permission_grant=yes no_UID_override=yes no_ready_claim=yes");System.err.flush();
        if(requestedMethod.getName().equals("resolveService"))return matches.get(0);
        Class<?> slice=Class.forName("android.content.pm.ParceledListSlice");Constructor<?> ctor=slice.getDeclaredConstructor(List.class);ctor.setAccessible(true);return ctor.newInstance(matches);
    }
