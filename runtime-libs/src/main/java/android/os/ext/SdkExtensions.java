package android.os.ext;

/** SDK extension version facade. */
public final class SdkExtensions {
    private SdkExtensions() {
    }

    public static int getExtensionVersion(int extension) {
        return VmSdkExtensions.getExtensionVersion(extension);
    }
}
