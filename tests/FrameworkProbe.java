/** Independent framework/JNI diagnostic. Never substitutes a native result. */
public final class FrameworkProbe {
    // Test expectation for the pinned Android 15 guest, not a returned JNI value.
    private static final int EXPECTED_GUEST_SDK = 35;

    private static boolean causedBy(Throwable error, Class<?> type) {
        for (int depth = 0; error != null && depth < 32; depth++, error = error.getCause())
            if (type.isInstance(error)) return true;
        return false;
    }

    public static void main(String[] args) {
        String phase = "CLASSLOAD";
        try {
            System.out.println("FRAMEWORK_PROBE_BEGIN expected_guest_sdk=" + EXPECTED_GUEST_SDK);
            System.out.println("FRAMEWORK_BOOTCLASSPATH=" + System.getProperty("java.boot.class.path", ""));
            Class<?> properties = Class.forName("android.os.SystemProperties", false, null);
            Class<?> version = Class.forName("android.os.Build$VERSION", false, null);
            System.out.println("FRAMEWORK_CLASSLOAD_OK");
            System.out.println("FRAMEWORK_PROPERTIES_LOADER=" + properties.getClassLoader());
            System.out.println("FRAMEWORK_VERSION_LOADER=" + version.getClassLoader());

            phase = "PROPERTY_BRIDGE_BOOTSTRAP";
            if (args.length != 1)
                throw new IllegalArgumentException("Expected explicit guest JNI bootstrap mode");
            if ("--without-bridge".equals(args[0])) {
                System.out.println("FRAMEWORK_PROPERTY_BRIDGE_SKIPPED diagnostic negative test");
            } else if ("--bootstrap-jni".equals(args[0])) {
                System.out.println("FRAMEWORK_PROPERTY_BRIDGE_MODE=guest-vm-bootstrap");
            } else {
                throw new IllegalArgumentException("Unknown guest JNI bootstrap mode");
            }

            phase = "SYSTEM_PROPERTIES_JNI";
            String sdk = (String) properties.getMethod("get", String.class)
                    .invoke(null, "ro.build.version.sdk");
            System.out.println("FRAMEWORK_PROPERTY_SDK=" + sdk);
            System.out.println("FRAMEWORK_SYSTEM_PROPERTIES_JNI_OK");
            phase = "GUEST_PROPERTY_SOURCE";
            if (!Integer.toString(EXPECTED_GUEST_SDK).equals(sdk)) {
                System.out.println("FRAMEWORK_PROPERTY_SOURCE_MISMATCH");
                System.err.println("Expected pinned guest SDK " + EXPECTED_GUEST_SDK
                        + ", actual native property value is " + sdk
                        + ". A host property result is not guest isolation.");
                System.exit(23);
                return;
            }

            phase = "PROPERTY_TYPES_AND_DEFAULTS";
            int intSdk = (Integer) properties.getMethod("getInt", String.class, int.class)
                    .invoke(null, "ro.build.version.sdk", -1);
            long longSdk = (Long) properties.getMethod("getLong", String.class, long.class)
                    .invoke(null, "ro.build.version.sdk", -1L);
            boolean secure = (Boolean) properties.getMethod("getBoolean", String.class, boolean.class)
                    .invoke(null, "ro.secure", false);
            String secureText = (String) properties.getMethod("get", String.class).invoke(null, "ro.secure");
            String missing = "keal_vm.probe.unknown.property.845e";
            String fallback = (String) properties.getMethod("get", String.class, String.class)
                    .invoke(null, missing, "GUEST_FALLBACK_OK");
            int fallbackInt = (Integer) properties.getMethod("getInt", String.class, int.class)
                    .invoke(null, missing, 876);
            long fallbackLong = (Long) properties.getMethod("getLong", String.class, long.class)
                    .invoke(null, missing, 12345L);
            boolean fallbackBool = (Boolean) properties.getMethod("getBoolean", String.class, boolean.class)
                    .invoke(null, missing, true);
            if (intSdk != EXPECTED_GUEST_SDK || longSdk != EXPECTED_GUEST_SDK
                    || secure != "1".equals(secureText) || !"GUEST_FALLBACK_OK".equals(fallback)
                    || fallbackInt != 876 || fallbackLong != 12345L || !fallbackBool)
                throw new IllegalStateException("Guest property typed/default semantics failed");
            System.out.println("FRAMEWORK_PROPERTY_TYPES_OK");

            phase = "BUILD_VERSION";
            int buildSdk = version.getField("SDK_INT").getInt(null);
            System.out.println("FRAMEWORK_BUILD_SDK=" + buildSdk);
            if (buildSdk != EXPECTED_GUEST_SDK)
                throw new IllegalStateException("Build.VERSION.SDK_INT is not the guest SDK");
            Class<?> build = Class.forName("android.os.Build", true, null);
            String model = (String) build.getField("MODEL").get(null);
            String propertyModel = (String) properties.getMethod("get", String.class)
                    .invoke(null, "ro.product.model");
            if (propertyModel.isEmpty() || !propertyModel.equals(model))
                throw new IllegalStateException("Build.MODEL does not match the guest property snapshot");
            System.out.println("FRAMEWORK_BUILD_MODEL=" + model);
            System.out.println("HELLO_GUEST_FRAMEWORK_OK");
        } catch (Throwable error) {
            System.out.println("FRAMEWORK_FAILURE_PHASE=" + phase);
            error.printStackTrace(System.err);
            if (causedBy(error, UnsatisfiedLinkError.class)) {
                System.out.println("FRAMEWORK_JNI_UNAVAILABLE");
                System.exit(21);
            } else if (causedBy(error, ClassNotFoundException.class)
                    || causedBy(error, NoClassDefFoundError.class)) {
                System.out.println("FRAMEWORK_CLASSLOAD_FAILED");
                System.exit(20);
            } else if (causedBy(error, ReflectiveOperationException.class)
                    || causedBy(error, SecurityException.class)) {
                System.out.println("FRAMEWORK_REFLECTION_BLOCKED");
                System.exit(22);
            } else {
                System.out.println("FRAMEWORK_PROBE_FAILED");
                System.exit(2);
            }
        }
    }
}
