    private static void observeOriginalSystemProviders() {
        Thread monitor=new Thread(() -> {
            for(int pass=0;pass<240;pass++){
                try {
                    Object local=Class.forName("com.android.server.LocalServices").getMethod("getService",Class.class).invoke(null,Class.forName("android.app.ActivityManagerInternal"));
                    if(local!=null&&local.getClass().getName().equals("com.android.server.am.ActivityManagerService$LocalService")){
                        Field enclosing=local.getClass().getDeclaredField("this$0");enclosing.setAccessible(true);Object ams=enclosing.get(local);
                        Field f=ams.getClass().getDeclaredField("mCpHelper");f.setAccessible(true);Object helper=f.get(ams);
                        Field installed=helper.getClass().getDeclaredField("mSystemProvidersInstalled");installed.setAccessible(true);
                        boolean actual; synchronized(ams){actual=installed.getBoolean(helper);}
                        if(actual){System.err.println("DEVELOPMENT_ORIGINAL_SYSTEM_PROVIDERS_FIELD mSystemProvidersInstalled=true source=original_ContentProviderHelper actual_owner_AMS=yes state_written_by_observer=no full_boot_claim=no");System.err.flush();return;}
                    }
                    Thread.sleep(1000);
                }catch(InterruptedException done){return;}
                catch(Throwable error){System.err.println("DEVELOPMENT_PROVIDER_OBSERVER_UNAVAILABLE "+error+" no_ready_claim=yes");return;}
            }
        },"keal_vm-development-provider-observer");monitor.setDaemon(true);monitor.start();
    }
