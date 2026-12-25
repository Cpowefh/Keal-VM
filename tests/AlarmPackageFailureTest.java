package keal.vm.guest;

/** The diagnostic must never substitute a result for the original decision. */
public final class AlarmPackageFailureTest {
    private static final String MESSAGE="Permission Denial: getIntentSender() from pid=5790, uid=10357 is not allowed to send as package android";
    private static final String AMS="com.android.server.am.ActivityManagerService";
    private static final StackTraceElement[] TRACE={
        new StackTraceElement(AMS,"getIntentSenderWithFeatureAsApp",null,1),
        new StackTraceElement(AMS,"getIntentSenderWithFeature",null,1),
        new StackTraceElement("android.app.PendingIntent","getBroadcastAsUser",null,1),
        new StackTraceElement("com.android.server.alarm.AlarmManagerService","onStart",null,1)
    };
    private static int checks;
    static void check(boolean condition){if(!condition)throw new AssertionError("case "+checks);checks++;}
    static SecurityException error(String message,StackTraceElement[] trace){
        SecurityException error=new SecurityException(message);error.setStackTrace(trace);return error;
    }
    static boolean matches(Throwable t){return KealBootstrap.AlarmPackageFailure.matches(t,5790,10357);}
    public static void main(String[] args){
        SecurityException denied=error(MESSAGE,TRACE);
        check(matches(denied));check(matches(new RuntimeException(denied)));check(!matches(null));
        check(!matches(new IllegalArgumentException(MESSAGE)));check(!matches(error(null,TRACE)));
        check(!KealBootstrap.AlarmPackageFailure.matches(denied,5789,10357));
        check(!KealBootstrap.AlarmPackageFailure.matches(denied,5790,10291));
        check(!matches(error(MESSAGE+".other",TRACE)));check(!matches(error(MESSAGE,new StackTraceElement[0])));
        for(int i=0;i<TRACE.length;i++){
            StackTraceElement[] changed=TRACE.clone();changed[i]=new StackTraceElement(TRACE[i].getClassName(),"other",null,1);
            check(!matches(error(MESSAGE,changed)));
            changed[i]=new StackTraceElement("other",TRACE[i].getMethodName(),null,1);
            check(!matches(error(MESSAGE,changed)));
        }
        check(KealBootstrap.AlarmPackageFailure.describe(1000,false).equals("resolved_different_app"));
        check(KealBootstrap.AlarmPackageFailure.describe(-1,false).equals("uid_unresolved"));
        check(KealBootstrap.AlarmPackageFailure.describe(10357,true).equals("subsequent_check_matches"));
        check(KealBootstrap.AlarmPackageFailure.conflict(10291,10291,10291,1000,1000,1000,false,true));
        check(KealBootstrap.AlarmPackageFailure.conflict(1010357,10357,1010357,1001000,1000,1001000,false,true));
        // Missing/foreign state, stale resolution, different user, aliasing and positive checks.
        check(!KealBootstrap.AlarmPackageFailure.conflict(10291,10291,10291,-1,1000,1000,false,true));
        check(!KealBootstrap.AlarmPackageFailure.conflict(10291,10291,10291,1001,1000,1000,false,true));
        check(!KealBootstrap.AlarmPackageFailure.conflict(10291,10291,10291,1000,1000,1000,true,true));
        check(!KealBootstrap.AlarmPackageFailure.conflict(10291,10291,10291,1000,1000,1000,false,false));
        check(!KealBootstrap.AlarmPackageFailure.conflict(1010357,10357,10357,1000,1000,1000,false,true));
        check(!KealBootstrap.AlarmPackageFailure.conflict(1010357,10357,1010357,1000,1000,1001000,false,true));
        check(!KealBootstrap.AlarmPackageFailure.conflict(10291,10291,10291,10291,10291,10291,false,true));
        check(!KealBootstrap.AlarmPackageFailure.conflict(1010357,10357,1010357,10357,10357,10357,false,true));
        check(!KealBootstrap.AlarmPackageFailure.conflict(10291,-1,10291,1000,1000,1000,false,true));
        check(!KealBootstrap.AlarmPackageFailure.conflict(10291,10291,10291,1000,-1,1000,false,true));
        // Reflective re-invocation: Method.invoke frames separate the original
        // AMS frames from PendingIntent, so only the two AMS frames are required.
        StackTraceElement[] reflective={TRACE[0],TRACE[1],new StackTraceElement("java.lang.reflect.Method","invoke",null,1)};
        check(KealBootstrap.AlarmPackageFailure.deniedForCaller(error(MESSAGE,reflective),5790,10357));
        check(!KealBootstrap.AlarmPackageFailure.deniedForCaller(error(MESSAGE,TRACE),5789,10357));
        check(!KealBootstrap.AlarmPackageFailure.deniedForCaller(error(MESSAGE,TRACE),5790,10291));
        check(!KealBootstrap.AlarmPackageFailure.deniedForCaller(new IllegalArgumentException(MESSAGE),5790,10357));
        check(!KealBootstrap.AlarmPackageFailure.deniedForCaller(error(MESSAGE+".x",reflective),5790,10357));
        check(!KealBootstrap.AlarmPackageFailure.deniedForCaller(null,5790,10357));
        check(!KealBootstrap.AlarmPackageFailure.deniedForCaller(error(MESSAGE,new StackTraceElement[]{TRACE[1],TRACE[0]}),5790,10357));
        System.out.println("ALARM_FAILURE_OBSERVER_OK cases="+checks+" failure_only=yes desktop_verified=no");
    }
}
