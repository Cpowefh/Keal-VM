package keal.vm;
import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.security.MessageDigest;
import java.util.HexFormat;
import java.util.Properties;

public final class ClockSpecVerifierTest {
    private static byte[] encode(Properties p) throws Exception {
        ByteArrayOutputStream out = new ByteArrayOutputStream(); p.store(out, "test"); return out.toByteArray();
    }
    private static void rejected(Properties p, Path file) throws Exception {
        try {
            ClockSpecVerifier.verify(new ByteArrayInputStream(encode(p)), file.toFile());
            throw new AssertionError("unsupported metadata was accepted");
        } catch (IOException expected) {
            if (!expected.getMessage().contains("CLOCK_SPEC_REJECTED")) throw expected;
        }
    }
    public static void main(String[] args) throws Exception {
        Path file = Files.createTempFile(Path.of(args[0]), "clock-spec-fixture-", ".jar");
        Files.writeString(file, "fixture content, not Android code");
        Properties p = new Properties();
        p.setProperty("class.descriptor", "Landroid/os/SystemClock;"); p.setProperty("methods.count", "4");
        p.setProperty("framework.sha256", HexFormat.of().formatHex(MessageDigest.getInstance("SHA-256").digest(Files.readAllBytes(file))));
        for (String method : new String[]{"uptimeMillis", "elapsedRealtime", "elapsedRealtimeNanos", "currentThreadTimeMillis"}) {
            p.setProperty("method." + method + ".descriptor", "()J");
            p.setProperty("method." + method + ".abi", "CriticalNative");
        }
        if (!ClockSpecVerifier.verify(new ByteArrayInputStream(encode(p)), file.toFile()).startsWith("CLOCK_SPEC_VERIFIED\n"))
            throw new AssertionError("valid artifact binding rejected");
        p.setProperty("method.uptimeMillis.abi", "ordinaryJNI"); rejected(p, file);
        p.setProperty("method.uptimeMillis.abi", "CriticalNative");
        p.setProperty("method.elapsedRealtime.descriptor", "(J)J"); rejected(p, file);
        p.setProperty("method.elapsedRealtime.descriptor", "()J");
        p.setProperty("class.descriptor", "Lwrong/Class;"); rejected(p, file);
        p.setProperty("class.descriptor", "Landroid/os/SystemClock;");
        Files.writeString(file, "different runtime artifact"); rejected(p, file);
        Files.delete(file);
        System.out.println("PASS: actual SHA-256 binding, CriticalNative ABI, class and method descriptors; altered runtime and unsupported metadata fail before launch");
    }
}
