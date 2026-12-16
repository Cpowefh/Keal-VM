package keal.vm;
import java.nio.ByteBuffer;
import java.nio.file.Files;
import java.nio.file.Path;

/** Test-only ordinary JVM receiver. No Android UI, guest service or display is simulated. */
public final class DisplayCpuPixelsTest {
    private static native int start(String logDir);
    private static native void stop();
    private static void require(boolean v,String msg) { if(!v)throw new AssertionError(msg); }
    public static void main(String[] args) throws Exception {
        System.load(args[0]);
        final int w=480,h=800,bytes=w*h*4;
        GuestRuntime rt=new GuestRuntime();
        ByteBuffer pixels=ByteBuffer.allocateDirect(bytes);
        long[] info=new long[4];
        require(start(args[1])==0,"receiver start failed");
        try {
            System.out.println("CPU_JNI_READY");System.out.flush();
            long deadline=System.nanoTime()+55_000_000_000L;
            while(info[0]<8 && System.nanoTime()<deadline) {
                int n=rt.nativeCopyDisplayFrameDirect(pixels,info,info[0],info[3]);
                require(n==0 || n==bytes,"unexpected frame size");
                if(n==0)Thread.sleep(5);
            }
            require(info[0]==8&&info[1]==w&&info[2]==h,"missing final frame or bad geometry");
            require(rt.nativeCopyDisplayFrameDirect(pixels,info,info[0],info[3])==0,"stale frame copied");
            byte[] expected=Files.readAllBytes(Path.of(args[1],"composer-aidl-cpu-pixels","producer.rgba"));
            require(expected.length==bytes && pixels.equals(ByteBuffer.wrap(expected)),"producer and JNI pixels differ");
            require(pixels.getInt(((h/2)*w+w/2)*4)==0xff0000ff && pixels.getInt(((h-2)*w+1)*4)==0x00ff00ff,"red/green check failed");
            System.out.println("CPU_JNI_EXACT_PIXELS_OK frames=8 bytes="+bytes+" full_frame_equal=yes center=red corner=green desktop=no");
        } finally {stop();}
    }
}
