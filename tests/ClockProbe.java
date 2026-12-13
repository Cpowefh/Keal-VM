import java.lang.reflect.Method;

/** Four real framework clock natives; no fabricated time and no Android stubs. */
public final class ClockProbe {
    private static volatile long sink;
    private static long read(Method method) throws Exception {
        return (Long) method.invoke(null);
    }
    private static void check(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }
    private static boolean causedBy(Throwable error, Class<?> type) {
        for (int n = 0; error != null && n < 32; n++, error = error.getCause())
            if (type.isInstance(error)) return true;
        return false;
    }
    public static void main(String[] args) {
        String phase = "CLASSLOAD";
        try {
            check(args.length == 1 && "--bootstrap-clock".equals(args[0]), "explicit clock bootstrap mode required");
            Class<?> clock = Class.forName("android.os.SystemClock", false, null);
            Method up = clock.getMethod("uptimeMillis");
            Method elapsed = clock.getMethod("elapsedRealtime");
            Method nanos = clock.getMethod("elapsedRealtimeNanos");
            Method cpu = clock.getMethod("currentThreadTimeMillis");
            System.out.println("CLOCK_PROBE_BEGIN");
            System.out.println("CLOCK_CLASSLOADER=" + clock.getClassLoader());
            System.out.println("CLOCK_CLASSLOAD_OK");
            phase = "MONOTONIC_READS";
            long previousUp = -1, previousElapsed = -1, previousNanos = -1, previousCpu = -1;
            for (int i = 0; i < 128; i++) {
                long u = read(up), e = read(elapsed), n = read(nanos), c = read(cpu);
                check(u > 0 && e > 0 && n > 0 && c >= 0, "non-positive kernel clock value");
                check(u >= previousUp && e >= previousElapsed && n >= previousNanos && c >= previousCpu,
                        "a supposedly monotonic clock moved backwards");
                check(e >= u, "elapsedRealtime precedes the earlier uptime sample");
                previousUp = u; previousElapsed = e; previousNanos = n; previousCpu = c;
            }
            System.out.println("CLOCK_MONOTONIC_OK");

            phase = "UNITS_AND_REFERENCE";
            for (int i = 0; i < 32; i++) {
                long n0 = read(nanos), m = read(elapsed), n1 = read(nanos);
                check(n0 / 1000000L <= m && m <= n1 / 1000000L, "elapsed milliseconds/nanoseconds disagree");
                long reference0 = System.nanoTime(), uptimeMs = read(up), reference1 = System.nanoTime();
                long roundedNs = Math.multiplyExact(uptimeMs, 1000000L);
                check(reference0 - 1000000L <= roundedNs && roundedNs <= reference1,
                        "uptime does not match the independent core monotonic reference");
            }
            System.out.println("CLOCK_UNITS_OK");

            phase = "SLEEP_AND_THREAD_CPU";
            long up0 = read(up), n0 = read(nanos), c0 = read(cpu);
            Thread.sleep(200);
            long c1 = read(cpu), n1 = read(nanos), up1 = read(up);
            long elapsedDelta = (n1 - n0) / 1000000L, cpuDelta = c1 - c0, uptimeDelta = up1 - up0;
            check(elapsedDelta >= 150 && uptimeDelta >= 150, "clock failed to advance across sleep");
            check(cpuDelta >= 0 && elapsedDelta - cpuDelta >= 100,
                    "thread CPU clock incorrectly counts the sleep interval");
            System.out.println("CLOCK_SLEEP_DELTA_MS=" + elapsedDelta + " uptime_delta_ms=" + uptimeDelta
                    + " thread_cpu_delta_ms=" + cpuDelta);
            System.out.println("CLOCK_SLEEP_OK");

            phase = "BUSY_THREAD_CPU";
            long busyCpu0 = read(cpu), busyWall0 = System.nanoTime();
            for (int i = 0; i < 250000; i++) sink = sink * 1664525L + i + 1013904223L;
            while (System.nanoTime() - busyWall0 < 30000000L) sink = sink * 33 + 7;
            long busyCpu1 = read(cpu), busyWall1 = System.nanoTime();
            long busyCpu = busyCpu1 - busyCpu0, busyWall = (busyWall1 - busyWall0) / 1000000L;
            check(busyCpu > 0 && busyCpu <= busyWall + 30, "thread CPU clock is constant or has invalid units");
            System.out.println("CLOCK_BUSY_CPU_DELTA_MS=" + busyCpu + " wall_delta_ms=" + busyWall);
            System.out.println("CLOCK_THREAD_CPU_OK");
            System.out.println("HELLO_GUEST_CLOCK_OK");
        } catch (Throwable error) {
            System.out.println("CLOCK_FAILURE_PHASE=" + phase);
            error.printStackTrace(System.err);
            if (causedBy(error, UnsatisfiedLinkError.class)) {
                System.out.println("CLOCK_JNI_UNAVAILABLE"); System.exit(31);
            } else if (causedBy(error, ClassNotFoundException.class) || causedBy(error, NoClassDefFoundError.class)) {
                System.out.println("CLOCK_CLASSLOAD_FAILED"); System.exit(30);
            } else if (causedBy(error, ReflectiveOperationException.class) || causedBy(error, SecurityException.class)) {
                System.out.println("CLOCK_REFLECTION_BLOCKED"); System.exit(33);
            } else {
                System.out.println("CLOCK_ASSERTION_FAILED"); System.exit(32);
            }
        }
    }
}
