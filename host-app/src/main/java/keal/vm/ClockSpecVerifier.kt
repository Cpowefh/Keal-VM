package keal.vm

import java.io.*
import java.security.MessageDigest
import java.util.Properties

/** Development-only clock ABI verifier; excluded from the production classes. */
object ClockSpecVerifier {
    @JvmStatic @Throws(IOException::class) fun verify(specification: InputStream,guestFramework: File): String {
        val p=Properties().apply { load(specification) }
        if(p.getProperty("class.descriptor")!="Landroid/os/SystemClock;" || p.getProperty("methods.count")!="4") throw IOException("CLOCK_SPEC_REJECTED: unexpected class or method count")
        for(method in arrayOf("uptimeMillis","elapsedRealtime","elapsedRealtimeNanos","currentThreadTimeMillis")) {
            if(p.getProperty("method.$method.descriptor")!="()J" || p.getProperty("method.$method.abi")!="CriticalNative") throw IOException("CLOCK_SPEC_REJECTED: unsupported ABI for $method")
        }
        val expected=p.getProperty("framework.sha256",""); if(!expected.matches(Regex("[0-9a-f]{64}"))) throw IOException("CLOCK_SPEC_REJECTED: invalid framework digest")
        val hash=MessageDigest.getInstance("SHA-256")
        FileInputStream(guestFramework).use { input -> val b=ByteArray(65536); while(true) { val n=input.read(b); if(n<0) break; hash.update(b,0,n) } }
        val actual=hash.digest().joinToString("") { "%02x".format(it.toInt() and 255) }
        if(actual!=expected) throw IOException("CLOCK_SPEC_REJECTED: guest framework.jar SHA-256 differs; do not register an assumed CriticalNative ABI")
        return "CLOCK_SPEC_VERIFIED\nframework.sha256=$actual\ndex.member=${p.getProperty("dex.member","")}\nclass=android.os.SystemClock methods=4 abi=CriticalNative descriptors=()J\n"
    }
}
