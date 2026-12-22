package android.content.res;

/**
 * VM 侧的 APK 资源取值面。
 *
 * <p>数据来源是 APK 里的资源表：APK 由 VM 自己解析并缓存（{@code g_resources_by_apk}），
 * 本类的方法在 LinkClass 时按描述符 + 完整签名绑到 VM 侧解析器，**不经宿主 ART、
 * 不读宿主 Resources**。
 *
 * <p>{@code android.content.Context}/{@code android.content.res.Resources} 只经这里
 * 取值，不直接触碰解析细节。
 */
public final class VmResources {
    private VmResources() {
    }

    public static native Resources getAppResources(
            android.content.Context context);

    public static native String getString(Resources resources, int id);

    public static native int getColor(Resources resources, int id);

    public static native float getDimension(Resources resources, int id);

    public static native int getDimensionPixelOffset(Resources resources, int id);

    public static native int getDimensionPixelSize(Resources resources, int id);

    public static native int getInteger(Resources resources, int id);

    public static native boolean getBoolean(Resources resources, int id);

    public static native long[] openRawFd(Resources resources, int id);
}
