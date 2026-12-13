package keal.vm;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Comparator;

/** Current-run export contract, not the retired mixed-history ART export. */
public final class DiagnosticBundleTest {
    private static void check(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }
    private static String export(Path run) throws Exception {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        DiagnosticBundle.write(out, run.toFile(), "test metadata");
        return out.toString(StandardCharsets.UTF_8);
    }
    public static void main(String[] args) throws Exception {
        Path base = Files.createTempDirectory(Path.of(args[0]), "bundle-test-");
        try {
            Path run = Files.createDirectory(base.resolve("current-run"));
            Path other = Files.createDirectory(base.resolve("other-run"));
            Files.writeString(run.resolve("run.properties"), "state=FAILED_FATAL\nbuild=identity-test\n");
            String complete = "首个错误: original bootstrap error\n"
                    + "a very long native stack frame\n".repeat(60000)
                    + "UNTRUNCATED_STDERR_TAIL_完整结尾\n";
            Files.writeString(run.resolve("boot_stderr.log"), complete, StandardCharsets.UTF_8);
            Files.writeString(run.resolve("boot_stdout.log"), "CURRENT_BOOT_STDOUT\n");
            Files.writeString(run.resolve("boot_report.txt"), "BOOT_ATTEMPT BLOCKED_PRIVATE_BINDER\nfull_Android_boot_verified=false\n");
            Files.writeString(run.resolve("boot_ld.config.txt"), "namespace.keal_vm_guest.visible = true\n");
            Files.writeString(run.resolve("bootclasspath.list"), "/system/framework/framework.jar\n");
            Files.writeString(run.resolve("private_binder_stderr.log"), "CURRENT_PRIVATE_BINDER\n");
            Files.writeString(run.resolve(DiagnosticBundle.SESSION_FILE), "COMPLETE_CURRENT_SESSION\n");
            Files.writeString(run.resolve("HelloGuest.dex"), "NOT_A_LOG_DO_NOT_EXPORT");
            Files.writeString(run.resolve("unknown.log"), "UNKNOWN_FILE_DO_NOT_EXPORT");
            Files.writeString(other.resolve("boot_stderr.log"), "FOREIGN_RUN_DO_NOT_EXPORT");
            Path legacy = Files.createDirectory(run.resolve("framework-test"));
            Files.writeString(legacy.resolve("art_stderr.log"), "LEGACY_NESTED_DO_NOT_EXPORT");
            String bundle = export(run);
            check(bundle.startsWith("Keal-VM current-run diagnostics\n"), "software identity header");
            check(bundle.contains("Scope: one selected run only"), "current-run scope");
            check(bundle.contains(complete), "large UTF-8 stderr must be byte-for-byte complete");
            check(bundle.contains("===== BEGIN boot_stderr.log ====="), "selected file label");
            check(bundle.contains("CURRENT_BOOT_STDOUT"), "stdout missing");
            check(bundle.contains("CURRENT_PRIVATE_BINDER"), "private Binder evidence missing");
            check(bundle.contains("COMPLETE_CURRENT_SESSION"), "session missing");
            check(bundle.contains("namespace.keal_vm_guest.visible = true"), "linker config missing");
            check(bundle.contains("full_Android_boot_verified=false"), "failure scope must be preserved");
            for (String excluded : new String[]{"NOT_A_LOG_DO_NOT_EXPORT", "UNKNOWN_FILE_DO_NOT_EXPORT", "FOREIGN_RUN_DO_NOT_EXPORT", "LEGACY_NESTED_DO_NOT_EXPORT"}) {
                check(!bundle.contains(excluded), "unrelated content exported: " + excluded);
            }
            check(bundle.endsWith("===== END OF CURRENT RUN =====\n"), "completed footer missing");
            boolean rejected = false;
            try { DiagnosticBundle.write(new ByteArrayOutputStream(), null, "metadata"); }
            catch (IOException expected) { rejected = true; }
            check(rejected, "null run must be rejected");
            rejected = false;
            try { export(other); } catch (IOException expected) { rejected = true; }
            check(rejected, "missing run.properties must be rejected");
            rejected = false;
            try {
                DiagnosticBundle.write(new OutputStream() {
                    public void write(int value) throws IOException { throw new IOException("disk full"); }
                }, run.toFile(), "metadata");
            } catch (IOException expected) { rejected = true; }
            check(rejected, "I/O errors must propagate");
            Path external = base.resolve("external.log");
            Files.writeString(external, "SYMLINK_CONTENT_DO_NOT_EXPORT");
            Path symlink = run.resolve("power_stderr.log");
            Files.createSymbolicLink(symlink, external);
            rejected = false;
            try { export(run); } catch (IOException expected) { rejected = true; }
            check(rejected, "known-file symlink must fail closed");
            check(Files.readString(external).equals("SYMLINK_CONTENT_DO_NOT_EXPORT"), "external file changed");
            Files.delete(symlink);
            DiagnosticBundle.clearBootFiles(run.toFile());
            check(!Files.exists(run.resolve("boot_stderr.log")), "selected boot log not cleared");
            check(Files.exists(run.resolve("run.properties")), "run metadata must survive boot-file cleanup");
            check(Files.exists(run.resolve(DiagnosticBundle.SESSION_FILE)), "session must survive cleanup");
            check(Files.exists(run.resolve("HelloGuest.dex")), "unrelated data must survive cleanup");
            check(Files.exists(other.resolve("boot_stderr.log")), "foreign run must survive cleanup");
            check(Files.exists(legacy.resolve("art_stderr.log")), "nested history must not be traversed");
            check(Files.readString(external).equals("SYMLINK_CONTENT_DO_NOT_EXPORT"), "external file modified during cleanup");
        } finally {
            try (var paths = Files.walk(base)) {
                for (Path p : paths.sorted(Comparator.reverseOrder()).toList()) Files.delete(p);
            }
        }
        System.out.println("PASS: Keal-VM current-run identity, full UTF-8 stderr, current-only known-file export, missing-run and symlink rejection, I/O propagation and scoped cleanup");
    }
}
