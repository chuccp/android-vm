package android.os.ext;

/**
 * Minimal AOSP android.os.ext.SdkExtensions. The VM does not expose SDK
 * extension levels, so every query returns zero.
 */
public final class SdkExtensions {

    private SdkExtensions() {
    }

    public static int getExtensionVersion(int extensionType) {
        return 0;
    }
}
