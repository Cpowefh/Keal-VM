import android.os.Handler;
import android.os.HandlerThread;
import android.os.SystemClock;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicInteger;

/** Uses actual guest ART and Handler, not AlarmManagerService or an alarm driver. */
public final class GuestHandlerTimerProbe {
    private static void require(boolean ok,String reason) { if(!ok)throw new AssertionError(reason); }
    public static void main(String[] args) {
        // A standalone app_process has other runtime workers after main returns.
        // End only this probe, after checking callback results and joining the thread.
        try { runProbe(); } catch(Throwable failure){
            failure.printStackTrace(System.err);System.err.flush();System.exit(71);return;
        }
        System.out.flush();System.exit(0);
    }
    private static void runProbe() throws Exception {
        HandlerThread thread=new HandlerThread("keal-test-original-handler");
        thread.start();
        AtomicInteger early=new AtomicInteger(),cancelled=new AtomicInteger(),scheduled=new AtomicInteger();
        CountDownLatch delivered=new CountDownLatch(2),finished=new CountDownLatch(1);
        long start;
        try {
            Handler handler=new Handler(thread.getLooper());
            start=SystemClock.uptimeMillis();long expiry=start+60,second=start+160;
            Runnable removed=cancelled::incrementAndGet;
            Runnable rescheduled=()->{
                if(SystemClock.uptimeMillis()<second)early.incrementAndGet();
                scheduled.incrementAndGet();delivered.countDown();
            };
            require(handler.postAtTime(removed,start+120),"cancel enqueue");handler.removeCallbacks(removed);
            require(handler.postAtTime(rescheduled,start+300),"first enqueue");handler.removeCallbacks(rescheduled);
            require(handler.postAtTime(rescheduled,second),"replacement enqueue");
            require(handler.postAtTime(()->{if(SystemClock.uptimeMillis()<expiry)early.incrementAndGet();delivered.countDown();},expiry),"expiry enqueue");
            require(handler.postAtTime(finished::countDown,start+420),"final barrier enqueue");
            require(delivered.await(5,TimeUnit.SECONDS)&&finished.await(5,TimeUnit.SECONDS),"handler deadline");
            require(cancelled.get()==0&&scheduled.get()==1&&early.get()==0,"unexpected callback counts");
        } finally {
            thread.quitSafely();thread.join(3000);
        }
        require(!thread.isAlive(),"handler teardown");
        System.out.println("GUEST_ART_HANDLER_OK uid="+android.os.Process.myUid()+" elapsed_uptime_ms="+(SystemClock.uptimeMillis()-start)+
                " expiry=yes disarm=yes reschedule=yes joined=yes wakeup=no alarm_service_fallback_verified=no");
    }
}
