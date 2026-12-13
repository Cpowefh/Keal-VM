    /** DEVELOPMENT EXPERIMENT ONLY. Read-only index of the already running
     * original core framework APK, NOT a stand-in PackageManagerService and NOT
     * an installed-package list. All install/user-data/dexopt methods fail.
     * The one core UID association is this runtime's ACTUAL file/process owner;
     * no logical Android UID 1000, host permission, or per-package isolation.
     */
    private static final class BootstrapCorePackage extends Binder {
        private static final String DESCRIPTOR="android.content.pm.IPackageManager";
        private final android.content.pm.ApplicationInfo core;
        private final Method lookup;
        private final Map<Integer,String> transactions=new HashMap<>();
        private final int ownerUid=android.os.Process.myUid();
        private final int ownerUser;
        BootstrapCorePackage(File root) throws Exception {
            ownerUser=(Integer)Class.forName("android.os.UserHandle").getDeclaredMethod("getUserId",int.class).invoke(null,ownerUid);
            File apk=child(root,"system/framework/framework-res.apk");
            if(!apk.isFile()||Files.isSymbolicLink(apk.toPath()))throw new IOException("No original core framework APK");
            android.system.StructStat stat=android.system.Os.stat(apk.getAbsolutePath());
            if(stat.st_uid!=ownerUid)throw new IOException("Core file/process actual UID mismatch");
            Class<?> input=Class.forName("android.content.pm.parsing.result.ParseInput"),callbackType=Class.forName("com.android.internal.pm.pkg.parsing.ParsingPackageUtils$Callback");
            Object parseInput=Class.forName("android.content.pm.parsing.result.ParseTypeImpl").getDeclaredMethod("forParsingWithoutPlatformCompat").invoke(null);
            Object callback=Proxy.newProxyInstance(callbackType.getClassLoader(),new Class<?>[]{callbackType},(proxy,method,args)->{
                String operation=method.getName();
                if(operation.equals("toString"))return "Keal-VMOriginalCoreParserCallbacks";
                if(operation.equals("hashCode"))return System.identityHashCode(proxy);
                if(operation.equals("equals"))return proxy==args[0];
                if(operation.equals("startParsingPackage")){
                    Class<?> impl=Class.forName("com.android.internal.pm.parsing.pkg.PackageImpl");
                    return impl.getDeclaredMethod("forParsing",String.class,String.class,String.class,android.content.res.TypedArray.class,boolean.class,callbackType).invoke(null,args[0],args[1],args[2],args[3],args[4],proxy);
                }
                Class<?> config=Class.forName("com.android.server.SystemConfig");Object actual=config.getDeclaredMethod("getInstance").invoke(null);
                if(operation.equals("getHiddenApiWhitelistedApps")||operation.equals("getInstallConstraintsAllowlist"))return config.getDeclaredMethod(operation).invoke(actual);
                if(operation.equals("hasFeature")){Object features=config.getDeclaredMethod("getAvailableFeatures").invoke(actual);return ((Map<?,?>)features).containsKey(args[0]);}
                throw new UnsupportedOperationException("Unknown original parser callback: "+operation);
            });
            Class<?> utils=Class.forName("com.android.internal.pm.pkg.parsing.ParsingPackageUtils");
            int parseFlags=utils.getDeclaredField("PARSE_IS_SYSTEM_DIR").getInt(null);
            Object result=utils.getDeclaredMethod("parseDefault",input,File.class,int.class,List.class,boolean.class,callbackType).invoke(null,parseInput,apk,parseFlags,Collections.emptyList(),false,callback);
            Class<?> parseResult=Class.forName("android.content.pm.parsing.result.ParseResult");
            if((Boolean)parseResult.getDeclaredMethod("isError").invoke(result))throw new IOException("Original core parse failed: "+parseResult.getDeclaredMethod("getErrorMessage").invoke(result),(Throwable)parseResult.getDeclaredMethod("getException").invoke(result));
            Object parsed=parseResult.getDeclaredMethod("getResult").invoke(result);
            Object app=parsed.getClass().getDeclaredMethod("toAppInfoWithoutState").invoke(parsed);
            if(!(app instanceof android.content.pm.ApplicationInfo))throw new IOException("Original modern core parser returned no ApplicationInfo");
            core=new android.content.pm.ApplicationInfo((android.content.pm.ApplicationInfo)app);
            if(!"android".equals(core.packageName))throw new IOException("Materialized core manifest is not android");
            // This is a new private-runtime metadata association to the actual
            // execution owner, not a kernel UID override or fabricated 1000.
            core.uid=stat.st_uid;
            Class<?> iface=Class.forName(DESCRIPTOR),stub=Class.forName(DESCRIPTOR+"$Stub");
            iface.getDeclaredMethod("getPackagesForUid",int.class);
            iface.getDeclaredMethod("getApplicationInfo",String.class,long.class,int.class);
            for(Field f:stub.getDeclaredFields())if(f.getName().startsWith("TRANSACTION_")){f.setAccessible(true);transactions.put(f.getInt(null),f.getName().substring(12));}
            lookup=Class.forName("android.os.ServiceManager").getDeclaredMethod("checkService",String.class);attachInterface(null,DESCRIPTOR);
            System.err.println("DEVELOPMENT_CORE_INDEX source_sha256="+hash(apk)+" parser=original_ParsingPackageUtils_parseDefault package="+core.packageName+" target_sdk="+core.targetSdkVersion+" actual_file_and_runtime_uid="+ownerUid+" installed_package_inventory_claim=no kernel_uid_emulation=no");System.err.flush();
        }
        @Override protected boolean onTransact(int code,Parcel data,Parcel reply,int flags) throws RemoteException {
            if(code==IBinder.INTERFACE_TRANSACTION){if(reply!=null)reply.writeString(DESCRIPTOR);return true;}
            try {IBinder live=(IBinder)lookup.invoke(null,"package");if(live!=null&&live!=this){data.setDataPosition(0);return live.transact(code,data,reply,flags);}}
            catch(ReflectiveOperationException ex){throw new IllegalStateException(ex);}
            String method=transactions.get(code);if(method==null)return super.onTransact(code,data,reply,flags);
            data.enforceInterface(DESCRIPTOR);if(reply==null||(flags&IBinder.FLAG_ONEWAY)!=0)return false;
            if(method.equals("getPackagesForUid")){
                int uid=data.readInt();data.enforceNoDataAvail();reply.writeNoException();reply.writeStringArray(uid==ownerUid?new String[]{core.packageName}:null);
                System.err.println("DEVELOPMENT_CORE_INDEX_QUERY method="+method+" actual_uid="+uid+" core_associated="+(uid==ownerUid));return true;
            }
            if(method.equals("getApplicationInfo")){
                String name=data.readString();long queryFlags=data.readLong();int user=data.readInt();data.enforceNoDataAvail();
                if(!core.packageName.equals(name)||user!=ownerUser){
                    reply.writeException(new UnsupportedOperationException("Only already-loaded original core APK metadata; query outside bootstrap scope"));return true;
                }
                reply.writeNoException();reply.writeTypedObject(new android.content.pm.ApplicationInfo(core),Parcelable.PARCELABLE_WRITE_RETURN_VALUE);
                System.err.println("DEVELOPMENT_CORE_INDEX_QUERY method="+method+" package="+name+" flags="+queryFlags+" target_sdk="+core.targetSdkVersion);return true;
            }
            System.err.println("DEVELOPMENT_CORE_INDEX_UNSUPPORTED method="+method+" no_install_success=yes");System.err.flush();
            reply.writeException(new UnsupportedOperationException("Development original-core manifest index only; operation not implemented: "+method));return true;
        }
    }
