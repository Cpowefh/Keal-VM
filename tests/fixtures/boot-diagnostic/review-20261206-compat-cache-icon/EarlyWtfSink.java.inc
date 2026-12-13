    /** Development diagnostic transport ONLY: do not recursively report a WTF
     * about missing DropBox through missing DropBox. Every original throwable
     * remains in raw stderr; uncaught exceptions/Watchdog are NOT intercepted.
     * Restore the platform's own reporter after a real DropBox is registered.
     */
    private static void installEarlyWtfSink() throws Exception {
        Class<?> log=Class.forName("android.util.Log"),iface=Class.forName("android.util.Log$TerribleFailureHandler");
        Method set=log.getDeclaredMethod("setWtfHandler",iface);Field old=log.getDeclaredField("sWtfHandler");old.setAccessible(true);Object original=old.get(null);
        Method lookup=Class.forName("android.os.ServiceManager").getDeclaredMethod("checkService",String.class);
        Object sink=Proxy.newProxyInstance(iface.getClassLoader(),new Class<?>[]{iface},(proxy,method,args)->{
            if(method.getName().equals("toString"))return "Keal-VMEarlyRawWtfReporter";
            if(method.getName().equals("hashCode"))return System.identityHashCode(proxy);
            if(method.getName().equals("equals"))return proxy==args[0];
            if(!method.getName().equals("onTerribleFailure"))throw new UnsupportedOperationException(method.getName());
            IBinder dropbox=(IBinder)lookup.invoke(null,"dropbox");
            if(dropbox!=null){
                set.invoke(null,original);System.err.println("DEVELOPMENT_WTF_REPORTER_HANDOFF real_dropbox_registered=yes original_handler_restored=yes");
                try{return method.invoke(original,args);}catch(InvocationTargetException error){throw error.getCause();}
            }
            System.err.println("DEVELOPMENT_EARLY_WTF_RAW_REPORT tag="+args[0]+" system_flag="+args[2]+" real_dropbox=unavailable original_throwable_preserved=yes no_service_ready_claim=yes");
            ((Throwable)args[1]).printStackTrace(System.err);System.err.flush();return null;
        });
        set.invoke(null,sink);System.err.println("DEVELOPMENT_EARLY_WTF_REPORTER target=raw_stderr no_DropBox_placeholder=yes uncaught_exception_handler_unchanged=yes Watchdog_unchanged=yes");System.err.flush();
    }
