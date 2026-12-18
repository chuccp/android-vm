package android.widget;

/**
 * Guest 侧 android.widget.Filter（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class Filter {

    public Filter() {
    }

    public void filter(java.lang.CharSequence a0) {
    }

    public void filter(java.lang.CharSequence a0, android.widget.Filter.FilterListener a1) {
    }

    public android.widget.Filter.FilterResults performFiltering(java.lang.CharSequence a0) {
        return null;
    }

    public void publishResults(java.lang.CharSequence a0, android.widget.Filter.FilterResults a1) {
    }

    public java.lang.CharSequence convertResultToString(java.lang.Object a0) {
        return null;
    }

    public interface FilterListener {

        default void onFilterComplete(int a0) {
        }
    }

    public class FilterResults {

        public int count = 0;
        public java.lang.Object values = null;

        public FilterResults() {
        }
    }
}
