package android.content.res;

/** VM 资产缝桥：base APK 与 split APK 的 assets/<name> 原始字节读取。 */
public final class VmAssets {
    private VmAssets() {}

    public static native byte[] open(String fileName);

    public static native byte[] openInApk(String apkPath, String fileName);

    public static native String[] list(String path);

    public static native String[] listInApk(String apkPath, String path);

    /** assets/<name> 的 APK fd + 数据区间：{fd, startOffset, length}；查无/压缩返回 null。 */
    public static native long[] openFd(String fileName);

    /** APK 内资源 XML（res/...）解析为 XmlResourceParser；查无/解析失败返回 null。 */
    public static native XmlResourceParser openXmlResourceParser(String apkPath, String fileName);
}
