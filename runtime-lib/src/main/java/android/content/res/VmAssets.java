package android.content.res;

/** VM 资产缝桥：base APK 与 split APK 的 assets/<name> 原始字节读取。 */
public final class VmAssets {
    private VmAssets() {}

    public static native byte[] open(String fileName);

    public static native byte[] openInApk(String apkPath, String fileName);
}
