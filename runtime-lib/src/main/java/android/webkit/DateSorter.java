package android.webkit;

/**
 * Guest 侧 android.webkit.DateSorter（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class DateSorter {

    public static final int DAY_COUNT = 5;

    public DateSorter() {
    }

    public DateSorter(android.content.Context a0) {
    }

    public int getIndex(long a0) {
        return 0;
    }

    public java.lang.String getLabel(int a0) {
        return null;
    }

    public long getBoundary(int a0) {
        return 0L;
    }
}
