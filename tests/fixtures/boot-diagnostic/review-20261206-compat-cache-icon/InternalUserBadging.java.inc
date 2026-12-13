    /** Bootstrap prewarm of ORIGINAL PM's derived user-badge cache from the
     * same process's ORIGINAL UserManagerInternal metadata. No user creation,
     * permission grant, synthetic user flags or public UMS check overrides.
     * Existing invalidation stays owned by original PMS/UserNeedsBadgingCache.
     */
    private static void prewarmOriginalUserBadging() {
        Thread worker=new Thread(()->{
            try {
                Class<?> services=Class.forName("com.android.server.LocalServices");Method get=services.getDeclaredMethod("getService",Class.class);
                Class<?> pmKey=Class.forName("android.content.pm.PackageManagerInternal"),userKey=Class.forName("com.android.server.pm.UserManagerInternal");
                long deadline=System.nanoTime()+45000000000L;
                while(System.nanoTime()<deadline){
                    Object pmLocal=get.invoke(null,pmKey),userLocal=get.invoke(null,userKey);
                    if(pmLocal==null||userLocal==null){Thread.sleep(10);continue;}
                    if(!pmLocal.getClass().getName().equals("com.android.server.pm.PackageManagerService$PackageManagerInternalImpl")||!userLocal.getClass().getName().equals("com.android.server.pm.UserManagerService$LocalService"))throw new IOException("Unexpected original PM/user local services");
                    Field owner=pmLocal.getClass().getDeclaredField("this$0");owner.setAccessible(true);Object pm=owner.get(pmLocal);
                    Field badgeField=pm.getClass().getDeclaredField("mUserNeedsBadging");badgeField.setAccessible(true);Object badge=badgeField.get(pm);
                    if(badge==null){Thread.sleep(10);continue;}
                    Field lockField=badge.getClass().getDeclaredField("mLock"),cacheField=badge.getClass().getDeclaredField("mUserCache");lockField.setAccessible(true);cacheField.setAccessible(true);
                    Object lock=lockField.get(badge);android.util.SparseBooleanArray cache=(android.util.SparseBooleanArray)cacheField.get(badge);
                    Method ids=userLocal.getClass().getDeclaredMethod("getUserIds"),info=userLocal.getClass().getDeclaredMethod("getUserInfo",int.class);ids.setAccessible(true);info.setAccessible(true);
                    int[] actualIds=(int[])ids.invoke(userLocal);if(actualIds.length==0||actualIds.length>128)throw new IOException("Original user metadata unavailable");
                    for(int id:actualIds){
                        Object actualInfo=info.invoke(userLocal,id);if(actualInfo==null)throw new IOException("Original user vanished during badge snapshot");
                        int actualId=actualInfo.getClass().getField("id").getInt(actualInfo);if(actualId!=id)throw new IOException("Original user ID mismatch");
                        boolean managed=(Boolean)actualInfo.getClass().getDeclaredMethod("isManagedProfile").invoke(actualInfo);
                        synchronized(lock){if(cache.indexOfKey(id)<0)cache.put(id,managed);}
                        System.err.println("DEVELOPMENT_ORIGINAL_USER_BADGE_CACHED user="+id+" managed="+managed+" source=original_UserManagerInternal no_user_created=yes no_permission_grant=yes no_public_user_service_replaced=yes");System.err.flush();
                    }
                    return;
                }
                System.err.println("DEVELOPMENT_ORIGINAL_USER_BADGE_UNAVAILABLE no_default_inserted=yes");
            }catch(Throwable error){System.err.println("DEVELOPMENT_ORIGINAL_USER_BADGE_FAILED no_default_inserted=yes");error.printStackTrace(System.err);System.err.flush();}
        },"keal_vm-original-user-badge-prewarm");worker.setDaemon(true);worker.start();
    }
