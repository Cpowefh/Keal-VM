package keal.vm;
import java.io.ByteArrayInputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.security.MessageDigest;
import java.util.HexFormat;
import java.util.concurrent.atomic.AtomicInteger;

/** Pure installer lifecycle tests, not a simulated Android runtime. */
public final class BootInstallerTest {
    static final byte[] DATA="test compressed asset placeholder".getBytes(StandardCharsets.UTF_8);
    static String metadata(String hash){return "version=20261213-keal-vm-boot-v1\nunpacked.bytes=16384\narchive.bytes="+DATA.length+"\narchive.sha256="+hash+"\n";}
    static BootInstaller.Assets assets(String hash){return name->new ByteArrayInputStream(name.equals("boot-runtime.properties")?metadata(hash).getBytes(StandardCharsets.UTF_8):DATA);}
    static int fixture(String archive,String destination){
        try {
            Path root=Path.of(destination);
            for(String name:new String[]{"system/lib64/libandroid_runtime.so","apex/com.android.art/lib64/libart.so","system/framework/framework.jar","system/framework/services.jar","system/etc/keal_vm-bootclasspath.list","system/etc/keal_vm-systemserverclasspath.list","system/etc/keal_vm-boot-libraries.list","system/etc/keal_vm-properties.files","system/etc/keal_vm-boot-overrides.prop"}){
                Path file=root.resolve(name);Files.createDirectories(file.getParent());Files.writeString(file,"fixture");
            }
            Files.writeString(root.resolve("boot-runtime-version.txt"),"20261213-keal-vm-boot-v1\n");return 10;
        }catch(IOException error){throw new RuntimeException(error);}
    }
    public static void main(String[] args)throws Exception{
        Path base=Files.createTempDirectory(Path.of(args[0]),"boot-installer-unit-");Path cache=Files.createDirectory(base.resolve("cache"));
        String hash=HexFormat.of().formatHex(MessageDigest.getInstance("SHA-256").digest(DATA));AtomicInteger calls=new AtomicInteger();
        BootInstaller.Extractor extractor=(a,d)->{calls.incrementAndGet();return fixture(a,d);};
        Path guest=base.resolve("good");BootInstaller.install(guest.toFile(),cache.toFile(),assets(hash),extractor);
        BootInstaller.install(guest.toFile(),cache.toFile(),assets(hash),extractor);
        if(calls.get()!=1||Files.exists(cache.resolve("boot-rootfs.tar.gz")))throw new AssertionError("cache or archive cleanup failure");
        try{BootInstaller.install(base.resolve("bad-hash").toFile(),cache.toFile(),assets("0".repeat(64)),extractor);throw new AssertionError("hash mismatch accepted");}
        catch(IOException expected){if(!expected.getMessage().contains("HASH_MISMATCH"))throw expected;}
        if(calls.get()!=1)throw new AssertionError("invalid archive reached native extraction");
        Path good=guest.resolve("boot-root"),rollback=guest.resolve(".boot-previous-v9");
        Path anr=good.resolve("data/anr");
        if(!Files.isDirectory(anr))throw new AssertionError("fresh ANR missing");
        Files.delete(anr);BootInstaller.install(guest.toFile(),cache.toFile(),assets(hash),extractor);
        if(!Files.isDirectory(anr)||calls.get()!=1)throw new AssertionError("ANR migration failed");
        Files.writeString(anr.resolve("keep"),"existing");
        BootInstaller.install(guest.toFile(),cache.toFile(),assets(hash),extractor);
        if(!Files.readString(anr.resolve("keep")).equals("existing"))throw new AssertionError("ANR lost");
        Files.delete(anr.resolve("keep"));Files.delete(anr);Files.createSymbolicLink(anr,base);
        try { BootInstaller.install(guest.toFile(),cache.toFile(),assets(hash),extractor);throw new AssertionError("ANR symlink followed"); }
        catch(IOException expected){if(!expected.getMessage().contains("Invalid runtime directory"))throw expected;}
        Files.delete(anr);
        System.out.println("ANR_DIR_OK fresh=yes cached_repair=yes existing_kept=yes symlink_rejected=yes desktop_verified=no");
        Files.move(good,rollback);Files.createDirectory(guest.resolve(".boot-staging-v9"));Files.writeString(guest.resolve(".boot-staging-v9/stale"),"partial");
        BootInstaller.install(guest.toFile(),cache.toFile(),assets(hash),extractor);
        if(calls.get()!=1||!Files.isDirectory(good)||Files.exists(rollback)||Files.exists(guest.resolve(".boot-staging-v9")))throw new AssertionError("interrupted activation recovery failed");
        Path old=base.resolve("old/boot-root");Files.createDirectories(old);Files.writeString(old.resolve("sentinel"),"preserve");
        try{BootInstaller.install(old.getParent().toFile(),cache.toFile(),assets(hash),(a,d)->-1);throw new AssertionError("failed native extraction accepted");}
        catch(IOException expected){if(!expected.getMessage().contains("STREAMING_UNPACK_FAILED"))throw expected;}
        if(!Files.readString(old.resolve("sentinel")).equals("preserve"))throw new AssertionError("previous boot root destroyed on failure");
        try {
            BootInstaller.install(old.getParent().toFile(),cache.toFile(),assets(hash),(a,d)->{
                fixture(a,d);Thread.currentThread().interrupt();return -1;
            });
            throw new AssertionError("interrupted native extraction was published");
        } catch(java.io.InterruptedIOException expected){
            if(!Thread.currentThread().isInterrupted())throw new AssertionError("lost cancellation");
        } finally {Thread.interrupted();}
        if(!Files.readString(old.resolve("sentinel")).equals("preserve") || Files.exists(old.getParent().resolve(".boot-staging-v9"))
                || Files.exists(cache.resolve("boot-rootfs.tar.gz")))throw new AssertionError("cancelled staging not rolled back");
        Thread.currentThread().interrupt();
        try{BootInstaller.install(base.resolve("cancel").toFile(),cache.toFile(),assets(hash),extractor);throw new AssertionError("cancellation ignored");}
        catch(java.io.InterruptedIOException expected){}finally{Thread.interrupted();}
        if(Files.exists(cache.resolve("boot-rootfs.tar.gz")))throw new AssertionError("cancelled archive retained");
        System.out.println("PASS: production installer hash/size binding, cache reuse, interrupted activation recovery, streaming failure rollback, cancellation and temporary-file cleanup");
    }
}
