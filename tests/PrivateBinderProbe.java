import android.os.*;
import java.lang.reflect.*;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.util.concurrent.*;

/** Actual pinned framework classes; no replacement android.* classes or mock services. */
public final class PrivateBinderProbe {
    static final String NAME="keal_vm.echo",DESCRIPTOR="keal.vm.Echo",CALLBACK="keal.vm.Callback";
    static final int ECHO=IBinder.FIRST_CALL_TRANSACTION+77,NESTED=ECHO+1,SLOW=ECHO+2,FD_ECHO=ECHO+3;
    static IBinder lookup(String name)throws Exception {
        return (IBinder)Class.forName("android.os.ServiceManager").getDeclaredMethod("checkService",String.class).invoke(null,name);
    }
    static IBinder service()throws Exception {
        for(int i=0;i<100;i++){IBinder b=lookup(NAME);if(b!=null)return b;Thread.sleep(50);}throw new AssertionError("private service missing");
    }
    private static void readFd(ParcelFileDescriptor pfd,String expected)throws Exception{
        java.io.FileDescriptor fd=pfd.getFileDescriptor();
        android.system.Os.lseek(fd,0,android.system.OsConstants.SEEK_SET);
        byte[] bytes=new byte[expected.length()];
        if(android.system.Os.read(fd,bytes,0,bytes.length)!=bytes.length||
           !expected.equals(new String(bytes,StandardCharsets.US_ASCII)))throw new AssertionError("FD contents");
    }
    private static void writeFd(ParcelFileDescriptor pfd,String value)throws Exception{
        java.io.FileDescriptor fd=pfd.getFileDescriptor();
        android.system.Os.lseek(fd,0,android.system.OsConstants.SEEK_SET);
        byte[] bytes=value.getBytes(StandardCharsets.US_ASCII);
        if(android.system.Os.write(fd,bytes,0,bytes.length)!=bytes.length)throw new AssertionError("short FD write");
    }
    public static void main(String[] args){
        try{run(args);}catch(Throwable e){while(e instanceof InvocationTargetException&&e.getCause()!=null)e=e.getCause();e.printStackTrace(System.err);System.err.flush();System.exit(71);}
    }
    static void run(String[] args)throws Exception {
        if(args[0].equals("server")){
            Binder binder=new Binder(){
                @Override protected boolean onTransact(int code,Parcel data,Parcel reply,int flags)throws RemoteException {
                    if(code==IBinder.INTERFACE_TRANSACTION){reply.writeString(DESCRIPTOR);return true;}
                    if(code==ECHO){data.enforceInterface(DESCRIPTOR);int n=data.readInt();reply.writeNoException();reply.writeInt(n*2);reply.writeInt(Binder.getCallingPid());reply.writeInt(Binder.getCallingUid());reply.writeInt(android.os.Process.myPid());return true;}
                    if(code==NESTED){
                        data.enforceInterface(DESCRIPTOR);IBinder callback=data.readStrongBinder();Parcel d=Parcel.obtain(),r=Parcel.obtain();
                        try{d.writeInterfaceToken(CALLBACK);d.writeInt(10);if(!callback.transact(1,d,r,0))throw new AssertionError("nested transact false");r.readException();int value=r.readInt();reply.writeNoException();reply.writeInt(value+1);}finally{d.recycle();r.recycle();}return true;
                    }
                    if(code==SLOW){data.enforceInterface(DESCRIPTOR);System.out.println("PRIVATE_SERVER_INFLIGHT");System.out.flush();try{Thread.sleep(45000);}catch(InterruptedException e){Thread.currentThread().interrupt();}reply.writeNoException();return true;}
                    return super.onTransact(code,data,reply,flags);
                }
            };
            binder.attachInterface(null,DESCRIPTOR);
            Class.forName("android.os.ServiceManager").getDeclaredMethod("addService",String.class,IBinder.class).invoke(null,NAME,binder);
            if(lookup(NAME)!=binder)throw new AssertionError("own service did not preserve its local Binder");
            System.out.println("PRIVATE_JAVA_SELF_LOOKUP_OK");
            System.out.println("PRIVATE_JAVA_SERVER_READY pid="+android.os.Process.myPid());System.out.flush();Thread.sleep(45000);System.exit(0);
        }else if(args[0].equals("debug")){
            Object infos=Class.forName("android.os.ServiceManager").getDeclaredMethod("getServiceDebugInfo").invoke(null);
            int count=java.lang.reflect.Array.getLength(infos),pid=-1;
            for(int i=0;i<count;i++){
                Object info=java.lang.reflect.Array.get(infos,i);
                String name=(String)info.getClass().getField("name").get(info);
                int servicePid=info.getClass().getField("debugPid").getInt(info);
                if(NAME.equals(name))pid=servicePid;
            }
            if(pid<=0)throw new AssertionError("live service missing from getServiceDebugInfo: count="+count);
            System.out.println("PRIVATE_JAVA_SERVICE_DEBUG_INFO_OK count="+count+" service_pid="+pid);
            System.out.flush();System.exit(0);
        }else if(args[0].equals("client")){
            if(lookup("keal_vm.definitely.absent")!=null)throw new AssertionError("missing service fabricated");
            IBinder binder=service();Parcel d=Parcel.obtain(),r=Parcel.obtain();
            try{d.writeInterfaceToken(DESCRIPTOR);d.writeInt(21);if(!binder.transact(ECHO,d,r,0))throw new AssertionError("transact false");r.readException();int value=r.readInt(),caller=r.readInt(),uid=r.readInt(),server=r.readInt();
                if(value!=42||caller!=android.os.Process.myPid()||uid!=android.os.Process.myUid()||server==caller)throw new AssertionError("reply or actual peer identity mismatch");
                System.out.println("PRIVATE_JAVA_CROSS_PROCESS_OK reply="+value+" client="+caller+" server="+server+" actual_uid="+uid);
            }finally{d.recycle();r.recycle();}
            Binder callback=new Binder(){@Override protected boolean onTransact(int code,Parcel data,Parcel reply,int flags){data.enforceInterface(CALLBACK);reply.writeNoException();reply.writeInt(data.readInt()+1);return true;}};callback.attachInterface(null,CALLBACK);
            d=Parcel.obtain();r=Parcel.obtain();try{d.writeInterfaceToken(DESCRIPTOR);d.writeStrongBinder(callback);if(!binder.transact(NESTED,d,r,0))throw new AssertionError("nested call false");r.readException();if(r.readInt()!=12)throw new AssertionError("nested reply mismatch");System.out.println("PRIVATE_JAVA_NESTED_CALLBACK_OK");}finally{d.recycle();r.recycle();}
            System.out.flush();System.exit(0);
        }else if(args[0].equals("fdserver")){
            Binder binder=new Binder(){
                @Override protected boolean onTransact(int code,Parcel data,Parcel reply,int flags)throws RemoteException {
                    if(code==IBinder.INTERFACE_TRANSACTION){reply.writeString(DESCRIPTOR);return true;}
                    if(code!=FD_ECHO)return super.onTransact(code,data,reply,flags);
                    data.enforceInterface(DESCRIPTOR);
                    reply.writeNoException();
                    reply.writeInt(android.os.Process.myPid());
                    for(int i=0;i<2;i++){
                        try(ParcelFileDescriptor fd=ParcelFileDescriptor.CREATOR.createFromParcel(data)){
                            readFd(fd,"ping"+i);
                            writeFd(fd,"pong"+i);
                            fd.writeToParcel(reply,0);
                        }catch(Exception failure){
                            throw new RemoteException(failure.toString());
                        }
                    }
                    return true;
                }
            };
            binder.attachInterface(null,DESCRIPTOR);
            Class.forName("android.os.ServiceManager").getDeclaredMethod("addService",String.class,IBinder.class).invoke(null,NAME+".fd",binder);
            System.out.println("PRIVATE_FD_SERVER_READY");
            System.out.flush();
            Thread.sleep(45000);
            System.exit(0);
        }else if(args[0].equals("fdclient")){
            IBinder binder=null;
            for(int i=0;i<100&&binder==null;i++){binder=lookup(NAME+".fd");if(binder==null)Thread.sleep(50);}
            if(binder==null)throw new AssertionError("fd service missing");
            File dir=new File("/data/local/tmp");
            dir.mkdirs();
            File first=File.createTempFile("keal_vm-fd-",".tmp",dir);
            File second=null;
            try{
                second=File.createTempFile("keal_vm-fd-",".tmp",dir);
                try(ParcelFileDescriptor one=ParcelFileDescriptor.open(first,ParcelFileDescriptor.MODE_READ_WRITE);
                    ParcelFileDescriptor two=ParcelFileDescriptor.open(second,ParcelFileDescriptor.MODE_READ_WRITE)){
                    ParcelFileDescriptor[] sent={one,two};
                    int initialFdCount=0;
                    for(int round=0;round<16;round++){
                        Parcel request=Parcel.obtain(),reply=Parcel.obtain();
                        try{
                            request.writeInterfaceToken(DESCRIPTOR);
                            for(int i=0;i<sent.length;i++){
                                writeFd(sent[i],"ping"+i);
                                sent[i].writeToParcel(request,0);
                            }
                            if(!binder.transact(FD_ECHO,request,reply,0))throw new AssertionError("fd transact false");
                            reply.readException();
                            if(reply.readInt()==android.os.Process.myPid())throw new AssertionError("same-process FD transaction");
                            for(int i=0;i<sent.length;i++){
                                try(ParcelFileDescriptor received=ParcelFileDescriptor.CREATOR.createFromParcel(reply)){
                                    if(android.system.Os.fstat(received.getFileDescriptor()).st_ino!=
                                       android.system.Os.fstat(sent[i].getFileDescriptor()).st_ino)
                                        throw new AssertionError("received a different file");
                                    readFd(received,"pong"+i);
                                    readFd(sent[i],"pong"+i);
                                }
                            }
                        }finally{request.recycle();reply.recycle();}
                        int count=new File("/proc/self/fd").list().length;
                        if(round==0)initialFdCount=count;
                        else if(count>initialFdCount+2)throw new AssertionError("received Parcel descriptors leaked");
                    }
                }
            }finally{
                if(second!=null)second.delete();
                first.delete();
            }
            System.out.println("PRIVATE_JAVA_FD_SCM_RIGHTS_OK");
            System.out.flush();
            System.exit(0);
        }else if(args[0].equals("watch")){
            CountDownLatch death=new CountDownLatch(1);service().linkToDeath(()->{System.out.println("PRIVATE_JAVA_DEATH_OK");System.out.flush();death.countDown();},0);
            System.out.println("PRIVATE_JAVA_WATCH_READY");System.out.flush();if(!death.await(30,TimeUnit.SECONDS))throw new AssertionError("death timeout");
            Thread.sleep(400);if(lookup(NAME)!=null)throw new AssertionError("dead owner service not removed");System.out.println("PRIVATE_JAVA_DEATH_CLEANUP_OK");System.out.flush();System.exit(0);
        }else if(args[0].equals("inflight")){
            Parcel d=Parcel.obtain(),r=Parcel.obtain();try{d.writeInterfaceToken(DESCRIPTOR);service().transact(SLOW,d,r,0);throw new AssertionError("dead owner transaction succeeded");}
            catch(DeadObjectException expected){System.out.println("PRIVATE_JAVA_INFLIGHT_OWNER_DEATH_OK");System.out.flush();}finally{d.recycle();r.recycle();}System.exit(0);
        }else throw new IllegalArgumentException("mode");
    }
}
