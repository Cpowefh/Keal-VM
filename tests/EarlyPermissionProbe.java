import android.os.Binder;
import android.os.IBinder;
import android.os.Parcel;
import android.os.RemoteException;
import java.lang.reflect.*;

/** Original pinned IPermissionController proxy; no Android SDK stub execution. */
public final class EarlyPermissionProbe {
    static final String NAME="keal_vm.tests.permission-switch";
    static final String DESCRIPTOR="android.os.IPermissionController";
    static IBinder lookup(String name)throws Exception {
        return (IBinder)Class.forName("android.os.ServiceManager").getDeclaredMethod("checkService",String.class).invoke(null,name);
    }
    static void add(String name,IBinder value)throws Exception {
        Class.forName("android.os.ServiceManager").getDeclaredMethod("addService",String.class,IBinder.class).invoke(null,name,value);
    }
    static void require(boolean value,String message){if(!value)throw new AssertionError(message);}
    public static void main(String[] args)throws Throwable {
        try{run(args);System.exit(0);}catch(InvocationTargetException e){throw e.getCause();}
    }
    static void run(String[] args)throws Exception {
        if(args[0].equals("server")){
            Class<?> type=Class.forName("keal.vm.guest.KealBootstrap$BootstrapPermission");
            Constructor<?> constructor=type.getDeclaredConstructor();constructor.setAccessible(true);
            IBinder early=(IBinder)constructor.newInstance();add("permission",early);
            Binder switcher=new Binder(){
                @Override protected boolean onTransact(int code,Parcel data,Parcel reply,int flags)throws RemoteException {
                    if(code!=1)return super.onTransact(code,data,reply,flags);
                    data.enforceNoDataAvail();
                    Binder replacement=new Binder(){
                        @Override protected boolean onTransact(int c,Parcel d,Parcel r,int f)throws RemoteException {
                            if(c==IBinder.INTERFACE_TRANSACTION){r.writeString(DESCRIPTOR);return true;}
                            if(c!=1)return super.onTransact(c,d,r,f);
                            d.enforceInterface(DESCRIPTOR);d.readString();d.readInt();d.readInt();d.enforceNoDataAvail();
                            r.writeNoException();r.writeInt(0);System.out.println("EARLY_PERMISSION_LIVE_REPLACEMENT_CHECK");System.out.flush();return true;
                        }
                    };
                    replacement.attachInterface(null,DESCRIPTOR);
                    try{add("permission",replacement);}catch(Exception e){throw new IllegalStateException(e);}
                    reply.writeNoException();return true;
                }
            };
            add(NAME,switcher);System.out.println("EARLY_PERMISSION_SERVER_READY actual_uid="+android.os.Process.myUid());System.out.flush();Thread.sleep(45000);return;
        }
        IBinder old=lookup("permission");require(old!=null,"no actual authority");
        Class<?> iface=Class.forName(DESCRIPTOR),stub=Class.forName(DESCRIPTOR+"$Stub");
        Object proxy=stub.getDeclaredMethod("asInterface",IBinder.class).invoke(null,old);
        require(proxy.getClass().getName().endsWith("$Proxy"),"not original remote proxy");
        Method check=iface.getDeclaredMethod("checkPermission",String.class,int.class,int.class);
        int pid=android.os.Process.myPid(),uid=android.os.Process.myUid();
        require((Boolean)check.invoke(proxy,"android.permission.ACCESS_SURFACE_FLINGER",pid,uid),"real same-UID private display authority denied");
        for(String permission:new String[]{null,"","android.permission.DUMP","android.permission.INSTALL_PACKAGES","android.permission.WRITE_SECURE_SETTINGS","unknown.permission"})
            require(!(Boolean)check.invoke(proxy,permission,pid,uid),"ungranted permission allowed: "+permission);
        require(!(Boolean)check.invoke(proxy,"android.permission.ACCESS_SURFACE_FLINGER",pid,uid+1),"wrong UID granted");
        require(!(Boolean)check.invoke(proxy,"android.permission.ACCESS_SURFACE_FLINGER",0,uid),"invalid PID granted");
        require(!(Boolean)check.invoke(proxy,"android.permission.ACCESS_SURFACE_FLINGER",pid,0),"root UID fabricated");
        try {iface.getDeclaredMethod("getPackagesForUid",int.class).invoke(proxy,uid);throw new AssertionError("package inventory fabricated");}
        catch(InvocationTargetException ex){require(ex.getCause() instanceof UnsupportedOperationException,"unsupported package query did not fail explicitly");}
        Parcel d=Parcel.obtain(),r=Parcel.obtain();
        try{require(!old.transact(0x00ffffff,d,r,0),"unknown metadata transaction accepted");}finally{d.recycle();r.recycle();}
        d=Parcel.obtain();r=Parcel.obtain();try{require(lookup(NAME).transact(1,d,r,0),"handoff request failed");r.readException();}finally{d.recycle();r.recycle();}
        require(!(Boolean)check.invoke(proxy,"android.permission.ACCESS_SURFACE_FLINGER",pid,uid),"cached bootstrap proxy failed to forward to live replacement");
        System.out.println("EARLY_PERMISSION_ORIGINAL_PROXY_OK same_real_uid_display_only=yes other_permissions_denied=yes package_queries_unsupported=yes cached_proxy_live_handoff=yes per_package_isolation_claim=no");System.out.flush();
    }
}
