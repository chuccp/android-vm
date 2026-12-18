package android.text;

/**
 * Guest 侧 android.text.SpanWatcher（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public interface SpanWatcher extends android.text.NoCopySpan {

    default void onSpanAdded(android.text.Spannable a0, java.lang.Object a1, int a2, int a3) {
    }

    default void onSpanRemoved(android.text.Spannable a0, java.lang.Object a1, int a2, int a3) {
    }

    default void onSpanChanged(android.text.Spannable a0, java.lang.Object a1, int a2, int a3, int a4, int a5) {
    }
}
