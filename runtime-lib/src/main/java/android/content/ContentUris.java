package android.content;

/**
 * Guest 侧 android.content.ContentUris（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ContentUris {

    public ContentUris() {
    }

    public static long parseId(android.net.Uri a0) {
        return 0L;
    }

    public static android.net.Uri.Builder appendId(android.net.Uri.Builder a0, long a1) {
        return null;
    }

    public static android.net.Uri withAppendedId(android.net.Uri a0, long a1) {
        return null;
    }

    public static android.net.Uri removeId(android.net.Uri a0) {
        return null;
    }
}
