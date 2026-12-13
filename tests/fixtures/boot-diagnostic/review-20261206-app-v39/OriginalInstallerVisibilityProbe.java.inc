    private static boolean originalInstallerProbeDone;
    // DEVELOPMENT observation only. No return value, permission, inventory,
    // identity or visibility-policy override; the original failing call resumes.
    private static void diagnoseOriginalInstallerCandidates() {
        if(originalInstallerProbeDone)return;originalInstallerProbeDone=true;
        try {
            Method get=Class.forName("com.android.server.LocalServices").getDeclaredMethod("getService",Class.class);
            Object local=get.invoke(null,Class.forName("android.content.pm.PackageManagerInternal"));
            if(local==null||!local.getClass().getName().equals("com.android.server.pm.PackageManagerService$PackageManagerInternalImpl"))throw new IOException("Original PMS local service unavailable");
            Field owner=local.getClass().getDeclaredField("this$0");owner.setAccessible(true);Object pm=owner.get(local);
            Field sf=pm.getClass().getDeclaredField("mSettings"),rf=pm.getClass().getDeclaredField("mComponentResolver");sf.setAccessible(true);rf.setAccessible(true);Object settings=sf.get(pm),resolver=rf.get(pm);
            Method setting=settings.getClass().getDeclaredMethod("getSettingLPr",int.class);setting.setAccessible(true);Object callerSetting=setting.invoke(settings,android.os.Process.myUid());
            Method snapshot=pm.getClass().getDeclaredMethod("snapshotComputer");snapshot.setAccessible(true);Object computer=snapshot.invoke(pm);
            android.content.Intent intent=new android.content.Intent("android.intent.action.INSTALL_PACKAGE").addCategory("android.intent.category.DEFAULT").setDataAndType(android.net.Uri.parse("content://com.example/foo.apk"),"application/vnd.android.package-archive");
            Method query=Class.forName("com.android.server.pm.resolution.ComponentResolverApi").getDeclaredMethod("queryActivities",Class.forName("com.android.server.pm.Computer"),android.content.Intent.class,String.class,long.class,int.class);query.setAccessible(true);
            List<?> real=(List<?>)query.invoke(resolver,computer,intent,"application/vnd.android.package-archive",0x1c0000L,0);
            System.err.println("DEVELOPMENT_ORIGINAL_INSTALLER_VISIBILITY_OBSERVED real_uid="+android.os.Process.myUid()+" real_caller_pid="+Binder.getCallingPid()+" original_callingSetting_present="+(callerSetting!=null)+" original_raw_resolver_matches="+(real==null?0:real.size())+" original_computer_query_preserved=yes no_UID_override=yes no_visibility_override=yes no_installer_created=yes");
            if(real!=null)for(Object value:real){android.content.pm.ResolveInfo ri=(android.content.pm.ResolveInfo)value;android.content.pm.ApplicationInfo ai=ri.activityInfo.applicationInfo;File apk=new File(ai.sourceDir);boolean privileged=(Boolean)ai.getClass().getDeclaredMethod("isPrivilegedApp").invoke(ai);
                System.err.println("DEVELOPMENT_ORIGINAL_INSTALLER_CANDIDATE component="+ri.activityInfo.packageName+"/"+ri.activityInfo.name+" original_privileged_flag="+privileged+" original_assigned_uid="+ai.uid+" actual_source="+apk+" source_exists="+apk.isFile()+" source_sha256="+(apk.isFile()?hash(apk):"absent")+" execution_uid_unchanged="+android.os.Process.myUid());
            }System.err.flush();
        }catch(Throwable error){System.err.println("DEVELOPMENT_ORIGINAL_INSTALLER_OBSERVATION_FAILED no_state_modified=yes");error.printStackTrace(System.err);System.err.flush();}
    }
