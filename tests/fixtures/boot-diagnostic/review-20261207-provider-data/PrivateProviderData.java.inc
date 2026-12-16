    /** Explicit host init of same-process original SettingsProvider private
     * storage, NOT installd success. Real filesystem owner remains app UID.
     * No database/default settings, guest ownership or package grants invented. */
    private static void prepareOriginalProviderData(File root,Object pm) throws Exception {
        final String name="com.android.providers.settings";
        Object pmLocal=Class.forName("com.android.server.LocalServices").getMethod("getService",Class.class).invoke(null,Class.forName("android.content.pm.PackageManagerInternal"));
        if(pmLocal==null||!pmLocal.getClass().getName().equals("com.android.server.pm.PackageManagerService$PackageManagerInternalImpl"))throw new IOException("Original local PMS unavailable");
        Field owner=pmLocal.getClass().getDeclaredField("this$0");owner.setAccessible(true);if(owner.get(pmLocal)!=pm)throw new IOException("PMS local and public owner differ");
        Object pkg=Class.forName("android.content.pm.PackageManagerInternal").getMethod("getPackage",String.class).invoke(pmLocal,name);
        Class<?> api=Class.forName("com.android.server.pm.pkg.AndroidPackage");
        if(pkg==null||!api.isInstance(pkg)||!name.equals(api.getMethod("getPackageName").invoke(pkg))||!"system".equals(api.getMethod("getProcessName").invoke(pkg)))throw new IOException("Original same-system-process SettingsProvider metadata unavailable");
        File original=new File((String)api.getMethod("getBaseApkPath").invoke(pkg)).getCanonicalFile(),expected=new File(root,"system/priv-app/SettingsProvider/SettingsProvider.apk").getCanonicalFile();
        if(!original.equals(expected)||!original.isFile()||Files.isSymbolicLink(original.toPath()))throw new IOException("SettingsProvider original source mismatch");
        Object local=Class.forName("com.android.server.LocalServices").getMethod("getService",Class.class).invoke(null,Class.forName("com.android.server.pm.UserManagerInternal"));
        if(local==null||!local.getClass().getName().equals("com.android.server.pm.UserManagerService$LocalService"))throw new IOException("Original local user metadata unavailable");
        Method ids=local.getClass().getDeclaredMethod("getUserIds");ids.setAccessible(true);int[] users=(int[])ids.invoke(local);if(users.length==0||users.length>128)throw new IOException("User count out of bounds");
        for(int user:users){
            if(user<0)throw new IOException("Original user ID negative");
            for(String family:new String[]{"data/user_de/","data/user/"}){
                File current=PrivateRuntimeDirectory.ensure(root,family+user+"/"+name);
                System.err.println("KealVM_PRIVATE_PROVIDER_DATA actual_path="+current+" actual_fs_uid="+android.os.Process.myUid()+" original_package="+name+" original_user="+user+" original_APK_sha256="+hash(original)+" initialization_owner=host_App_private_runtime installd_success_claim=no guest_chown=no encryption_emulated=no database_created=no");System.err.flush();
            }
        }
    }
