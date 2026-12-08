package android.os.ext;

public final class VmSdkExtensions {
    private VmSdkExtensions() {
    }

    public static native int getExtensionVersion(int extension);
}
