    /** Process-local bootstrap role discovery. Only this original live Computer's
     * AppsFilterSnapshot client is adapted; the original global AppsFilter,
     * package/UID inventory, permission state and public queries are untouched.
     * A real pre-service constructor query may see a candidate only when the
     * ORIGINAL raw resolver returns it for that role. No ResolveInfo is created.
     */
    static final class InternalRoleQueryGate {
        static String role(boolean bootstrapThread,boolean actualSelfCaller,boolean unpublished,boolean sameLiveComputer,boolean actualUid,boolean callerSettingAbsent,int user,StackTraceElement[] frames){
            if(!bootstrapThread||!actualSelfCaller||!unpublished||!sameLiveComputer||!actualUid||!callerSettingAbsent||user!=0)return null;
            String role=null;boolean constructor=false,query=false;
            for(StackTraceElement frame:frames){
                if(frame.getClassName().equals("com.android.server.pm.PackageManagerService")){
                    String method=frame.getMethodName();
                    if(method.equals("getRequiredInstallerLPr"))role="installer";
                    else if(method.equals("getRequiredUninstallerLPr"))role="uninstaller";
                    else if(method.equals("getRequiredPermissionControllerLPr"))role="permission-controller";
                    else if(method.equals("getStorageManagerPackageName"))role="storage-manager";
                    else if(method.equals("getSetupWizardPackageNameImpl"))role="setup-wizard";
                    else if(method.equals("<init>"))constructor=true;
                }
                if(frame.getClassName().equals("com.android.server.pm.ComputerEngine")&&frame.getMethodName().equals("queryIntentActivitiesInternal"))query=true;
            }
            return constructor&&query?role:null;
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
                long deadline=System.nanoTime()+150000000000L;Object last=null;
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
                                    android.content.Intent intent;String type=null;long flags=0x1c0000L;
                                    if(role.equals("installer")){type="application/vnd.android.package-archive";intent=new android.content.Intent("android.intent.action.INSTALL_PACKAGE").addCategory("android.intent.category.DEFAULT").setDataAndType(android.net.Uri.parse("content://com.example/foo.apk"),type);}
                                    else if(role.equals("uninstaller"))intent=new android.content.Intent("android.intent.action.UNINSTALL_PACKAGE").addCategory("android.intent.category.DEFAULT").setData(android.net.Uri.fromParts("package","foo.bar",null));
                                    else if(role.equals("permission-controller"))intent=new android.content.Intent("android.intent.action.MANAGE_PERMISSIONS").addCategory("android.intent.category.DEFAULT");
                                    else if(role.equals("storage-manager")){intent=new android.content.Intent("android.os.storage.action.MANAGE_STORAGE");flags=0x1c0200L;}
                                    else if(role.equals("setup-wizard")){intent=new android.content.Intent("android.intent.action.MAIN").addCategory("android.intent.category.SETUP_WIZARD");flags=0x1c0200L;}
                                    else throw new IOException("Unsupported internal role");
                                    List<?> matches=(List<?>)originalQuery.invoke(resolver,actualComputer,intent,type,flags,0);
                                    if(matches!=null)for(Object item:matches){
                                        android.content.pm.ResolveInfo ri=(android.content.pm.ResolveInfo)item;
                                        if(ri.activityInfo!=null&&name.equals(ri.activityInfo.packageName)&&ri.activityInfo.applicationInfo.uid==id){
                                            File source=new File(ri.activityInfo.applicationInfo.sourceDir).getCanonicalFile();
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
