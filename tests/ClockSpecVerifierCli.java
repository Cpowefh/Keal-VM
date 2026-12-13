package keal.vm;
import java.io.FileInputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
/** Host regression uses the exact production verifier, not a duplicated fixture. */
public final class ClockSpecVerifierCli {
    public static void main(String[] args) throws Exception {
        if (args.length != 3) throw new IllegalArgumentException("spec framework.jar proof");
        Path proof = Path.of(args[2]);
        Files.deleteIfExists(proof);
        try (FileInputStream in = new FileInputStream(args[0])) {
            String verified = ClockSpecVerifier.verify(in, Path.of(args[1]).toFile());
            Files.write(proof, verified.getBytes(StandardCharsets.UTF_8));
            System.out.print(verified);
        }
    }
}
