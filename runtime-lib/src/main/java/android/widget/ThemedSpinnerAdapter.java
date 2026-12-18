package android.widget;

/**
 * Guest 侧 android.widget.ThemedSpinnerAdapter（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public interface ThemedSpinnerAdapter extends android.widget.SpinnerAdapter {

    default void setDropDownViewTheme(android.content.res.Resources.Theme a0) {
    }

    default android.content.res.Resources.Theme getDropDownViewTheme() {
        return null;
    }
}
