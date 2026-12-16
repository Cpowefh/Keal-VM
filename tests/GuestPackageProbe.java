import android.app.Activity;
import android.content.pm.Signature;
import android.content.res.AssetManager;
import android.content.res.Configuration;
import android.content.res.Resources;
import android.graphics.Bitmap;
import android.os.Build;
import android.os.Process;
import android.system.Os;
import android.system.OsConstants;
import android.system.StructStat;
import android.util.DisplayMetrics;
import dalvik.system.PathClassLoader;
import java.io.File;
import java.lang.reflect.Method;
import java.nio.ByteBuffer;
import java.nio.file.Files;
import java.security.MessageDigest;

/** Development-only guest ART process. Only accepts the local fixture built by
 * guest_package_probe.py. Never packaged into Keal-VM or loaded in SystemServer. */
public final class GuestPackageProbe {
    private static final String PKG = "keal.vm.scanprobe";
    private static final String ENTRY = PKG + ".ProbeActivity";
    private static final String SCOPE = " installed=no activity_started=no desktop_verified=no";

    private static void require(boolean condition, String reason) {
        if (!condition) throw new AssertionError(reason);
    }
    private static String sha(byte[] data) throws Exception {
        StringBuilder out = new StringBuilder();
        for (byte b : MessageDigest.getInstance("SHA-256").digest(data))
            out.append(Integer.toHexString(256 + (b & 255)).substring(1));
        return out.toString();
    }
    private static void checkFile(File apk) throws Exception {
        StructStat st = Os.lstat(apk.getPath());
        if (!OsConstants.S_ISREG(st.st_mode) || st.st_uid != Process.myUid()
                || (st.st_mode & 0222) != 0 || st.st_size <= 0 || st.st_size > 1_048_576
                || !apk.getAbsoluteFile().equals(apk.getCanonicalFile()))
            throw new SecurityException("file");
    }
    private static void verify(File apk, String signer, String digest) throws Exception {
        checkFile(apk);
        Class<?> input = Class.forName("android.content.pm.parsing.result.ParseInput");
        Class<?> result = Class.forName("android.content.pm.parsing.result.ParseResult");
        Class<?> utils = Class.forName("android.content.pm.parsing.ApkLiteParseUtils");
        Object parser = Class.forName("android.content.pm.parsing.result.ParseTypeImpl")
                .getMethod("forParsingWithoutPlatformCompat").invoke(null);
        // Original parser, certificate collection with NO system-dir/skip-verify flags.
        int flags = Class.forName("android.content.pm.PackageParser")
                .getField("PARSE_COLLECT_CERTIFICATES").getInt(null);
        require(flags == 32, "unexpected parser ABI");
        Object parsed = utils.getMethod("parseApkLite", input, File.class, int.class)
                .invoke(null, parser, apk, flags);
        if ((Boolean) result.getMethod("isError").invoke(parsed)) {
            int code = (Integer) result.getMethod("getErrorCode").invoke(parsed);
            System.err.println("GUEST_APK_PARSE_ERROR file=" + apk.getName() + " code=" + code
                    + " message=" + result.getMethod("getErrorMessage").invoke(parsed) + SCOPE);
            throw new SecurityException("parse:" + code);
        }
        Object lite = result.getMethod("getResult").invoke(parsed);
        Class<?> type = Class.forName("android.content.pm.parsing.ApkLite");
        require(PKG.equals(type.getMethod("getPackageName").invoke(lite))
                && (Long) type.getMethod("getLongVersionCode").invoke(lite) == 1L
                && (Integer) type.getMethod("getTargetSdkVersion").invoke(lite) == 35
                && type.getMethod("getSplitName").invoke(lite) == null
                && !(Boolean) type.getMethod("isSplitRequired").invoke(lite), "fixture metadata");
        Object signing = type.getMethod("getSigningDetails").invoke(lite);
        Signature[] certs = (Signature[]) signing.getClass().getMethod("getSignatures").invoke(signing);
        int scheme = (Integer) signing.getClass().getMethod("getSignatureSchemeVersion").invoke(signing);
        require(scheme == 3 && certs != null && certs.length == 1, "expected a single V3 signer");
        if (!sha(certs[0].toByteArray()).equals(signer)) throw new SecurityException("signer");
        if (!sha(Files.readAllBytes(apk.toPath())).equals(digest)) throw new SecurityException("digest");
    }
    private static void reject(File apk, String signer, String digest, String expected) throws Exception {
        try { verify(apk, signer, digest); }
        catch (SecurityException denied) {
            if (!expected.equals(denied.getMessage())) throw denied;
            System.out.println("GUEST_APK_REJECT file=" + apk.getName() + " reason=" + expected
                    + " before_classload=yes" + SCOPE);
            return;
        }
        throw new AssertionError("unexpected acceptance: " + apk);
    }
    private static void run(String[] args) throws Exception {
        require(Build.VERSION.SDK_INT == 35 && args.length == 2, "guest ABI or arguments");
        File dir = new File(System.getenv("KEAL_VM_BOOT_LOG_DIR")).getCanonicalFile();
        File apk = new File(dir, "probe.apk");
        String signer = args[0], digest = args[1];
        require(signer.matches("[a-f0-9]{64}") && digest.matches("[a-f0-9]{64}"), "pins");
        reject(new File(dir, "unsigned.apk"), signer, digest, "parse:-103");
        reject(new File(dir, "tampered.apk"), signer, digest, "parse:-103");
        reject(new File(dir, "writable.apk"), signer, digest, "file");
        reject(new File(dir, "link.apk"), signer, digest, "file");
        reject(apk, digest, digest, "signer");
        reject(apk, signer, signer, "digest");
        verify(apk, signer, digest);
        System.out.println("GUEST_APK_VERIFIED package=" + PKG + " version=1 target=35 v3_signer="
                + signer + " apk_sha256=" + digest + " uid=" + Process.myUid() + SCOPE);
        ClassLoader parent = GuestPackageProbe.class.getClassLoader();
        try { parent.loadClass(ENTRY); throw new AssertionError("fixture leaked into harness"); }
        catch (ClassNotFoundException expected) { /* Separate DEX is mandatory. */ }
        PathClassLoader loader = new PathClassLoader(apk.getPath(), parent);
        Class<?> entry = loader.loadClass(ENTRY);
        require(entry.getClassLoader() == loader && entry.getSuperclass() == Activity.class, "class owner");
        Method render = entry.getDeclaredMethod("render", Resources.class, int.class);
        Class<?> assetType = Class.forName("android.content.res.ApkAssets");
        Class<?> builderType = Class.forName("android.content.res.AssetManager$Builder");
        Object builder = builderType.getConstructor().newInstance();
        try (AutoCloseable asset = (AutoCloseable) assetType.getMethod("loadFromPath", String.class)
                .invoke(null, apk.getPath())) {
            builderType.getMethod("addApkAssets", assetType).invoke(builder, asset);
            try (AssetManager assets = (AssetManager) builderType.getMethod("build").invoke(builder)) {
                DisplayMetrics metrics = new DisplayMetrics(); metrics.setToDefaults();
                Configuration config = new Configuration(); config.setToDefaults();
                Resources resources = new Resources(assets, metrics, config);
                for (int phase = 0; phase < 2; ++phase) {
                    Bitmap frame = (Bitmap) render.invoke(null, resources, phase);
                    try {
                        require(frame.getWidth() == 480 && frame.getHeight() == 800
                                && frame.getConfig() == Bitmap.Config.ARGB_8888 && frame.getRowBytes() == 1920,
                                "bitmap bounds");
                        int mint = 0xff6fe2c3, sun = 0xffffb560, bg = 0xff102035;
                        require(frame.getPixel(160, 400) == (phase == 0 ? mint : bg)
                                && frame.getPixel(320, 400) == (phase == 0 ? bg : sun)
                                && frame.getPixel(8, 8) == bg, "fixture pixels");
                        ByteBuffer pixels = ByteBuffer.allocate(frame.getByteCount());
                        frame.copyPixelsToBuffer(pixels);
                        File raw = new File(dir, "canvas-" + phase + ".rgba");
                        Files.write(raw.toPath(), pixels.array(), java.nio.file.StandardOpenOption.CREATE_NEW);
                        System.out.println("GUEST_APK_CANVAS phase=" + phase + " bytes=" + pixels.position()
                                + " sha256=" + sha(pixels.array()) + SCOPE);
                    } finally { frame.recycle(); }
                }
            }
        }
        System.out.println("GUEST_APK_RENDER_OK uid=" + Process.myUid()
                + " class_owner=fixture_APK resource_table=fixture_APK bitmap_count=2" + SCOPE);
    }
    public static void main(String[] args) {
        try { run(args); }
        catch (Throwable error) { error.printStackTrace(System.err); System.err.flush(); System.exit(71); }
        System.out.flush(); System.exit(0);
    }
}
