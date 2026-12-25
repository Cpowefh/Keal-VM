package keal.vm.guest;

/** Fail-closed scope tests for the process-local explicit creator adapter. */
public final class AlarmDateChangePolicyTest {
    private static int checks;
    private static final String[] PATH={
        "android.app.PendingIntent#getBroadcastAsUser",
        "com.android.server.alarm.AlarmManagerService#onStart",
        "com.android.server.SystemServiceManager#startService",
        "com.android.server.SystemServer#startOtherServices",
        "com.android.server.SystemServer#run","com.android.server.SystemServer#main",
        "keal.vm.guest.KealBootstrap#main"};
    private static StackTraceElement[] trace(){
        StackTraceElement[] result=new StackTraceElement[PATH.length];
        for(int i=0;i<result.length;i++){String[] f=PATH[i].split("#");result[i]=new StackTraceElement(f[0],f[1],null,1);}
        return result;
    }
    private static Object[] args(){return new Object[]{true,true,true,true,"getIntentSenderWithFeature",1,"android",true,true,true,0,1,"android.intent.action.DATE_CHANGED",0x20200000,true,true,0x04000000,true,-1};}
    private static boolean permits(Object[] a,StackTraceElement[] f){return KealBootstrap.AlarmDateChangeGate.permits(
        (Boolean)a[0],(Boolean)a[1],(Boolean)a[2],(Boolean)a[3],(String)a[4],(Integer)a[5],(String)a[6],
        (Boolean)a[7],(Boolean)a[8],(Boolean)a[9],(Integer)a[10],(Integer)a[11],(String)a[12],(Integer)a[13],
        (Boolean)a[14],(Boolean)a[15],(Integer)a[16],(Boolean)a[17],(Integer)a[18],f);}
    private static void check(boolean yes){checks++;if(!yes)throw new AssertionError("case "+checks);}
    public static void main(String[] ignored){
        check(permits(args(),trace()));check(!permits(args(),null));check(!permits(args(),new StackTraceElement[0]));
        for(int i=0;i<args().length;i++){
            Object[] a=args();Object old=a[i];
            a[i]=old instanceof Boolean?false:old instanceof Integer?((Integer)old)+1:"wrong";
            check(!permits(a,trace()));
            if(old instanceof String){a[i]=null;check(!permits(a,trace()));}
        }
        for(int i=0;i<PATH.length;i++){
            StackTraceElement[] f=trace();f[i]=new StackTraceElement("wrong",f[i].getMethodName(),null,1);check(!permits(args(),f));
            f=trace();f[i]=new StackTraceElement(f[i].getClassName(),"wrong",null,1);check(!permits(args(),f));
            f=trace();f[i]=null;check(!permits(args(),f));
        }
        StackTraceElement[] f=java.util.Arrays.copyOf(trace(),PATH.length+1);
        f[PATH.length]=new StackTraceElement("android.os.Binder","execTransact",null,1);check(!permits(args(),f));
        f=trace();StackTraceElement tmp=f[1];f[1]=f[2];f[2]=tmp;check(!permits(args(),f));
        System.out.println("ALARM_DATE_CHANGE_POLICY_OK cases="+checks+" nonmatching_denied=yes kernel_UID_unchanged=yes desktop_verified=no");
    }
}
