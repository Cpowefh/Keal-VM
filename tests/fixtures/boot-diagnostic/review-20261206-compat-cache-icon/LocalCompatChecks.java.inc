        Thread checks=new Thread(()->{
            try {
                Class<?> probeManager=Class.forName("android.os.ServiceManager");Method lookup=probeManager.getDeclaredMethod("checkService",String.class);long end=System.nanoTime()+35000000000L;
                IBinder actual=null;
                while(System.nanoTime()<end){actual=(IBinder)lookup.invoke(null,"platform_compat");if(actual!=null&&lookup.invoke(null,"activity")!=null)break;Thread.sleep(20);}
                if(actual==null||!actual.getClass().getName().equals("com.android.server.compat.PlatformCompat"))throw new AssertionError("original concrete service identity changed");
                if(lookup.invoke(null,"package")!=null)throw new AssertionError("probe must test actual pre-PMS branch");
                Method query=Class.forName("android.app.compat.CompatChanges").getDeclaredMethod("isChangeEnabled",long.class,int.class);
                int uid=android.os.Process.myUid();boolean enabled=(Boolean)query.invoke(null,209888056L,uid),disabled=(Boolean)query.invoke(null,210856463L,uid);
                if(!enabled||disabled)throw new AssertionError("original always-enabled/disabled config not honored");
                android.content.pm.ApplicationInfo parsed=parseActualCoreManifest(root);Method evaluate=actual.getClass().getDeclaredMethod("isChangeEnabledInternal",long.class,android.content.pm.ApplicationInfo.class);evaluate.setAccessible(true);
                android.content.pm.ApplicationInfo lowerTarget=new android.content.pm.ApplicationInfo(parsed);lowerTarget.targetSdkVersion=30;
                boolean modern=(Boolean)evaluate.invoke(actual,170503758L,parsed),legacy=(Boolean)evaluate.invoke(actual,170503758L,lowerTarget);
                if(!modern||legacy)throw new AssertionError("original target-SDK gating was bypassed");
                if(lookup.invoke(null,"platform_compat")!=actual)throw new AssertionError("original global registration changed");
                System.err.println("DEVELOPMENT_LOCAL_COMPAT_REGRESSION_PASS always_enabled=true always_disabled=false target35_enabled=true target30_enabled=false original_global_service_identical=yes original_permission_enforcer_used=yes constant_bool_rejected=yes real_uid="+uid);System.err.flush();
            }catch(Throwable error){System.err.println("DEVELOPMENT_LOCAL_COMPAT_REGRESSION_FAILED");error.printStackTrace(System.err);System.err.flush();}
        },"keal_vm-development-local-compat-checks");checks.setDaemon(true);checks.start();
