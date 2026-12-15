package android.widget;

import android.content.Context;
import android.util.AttributeSet;
/**
 * Guest 侧 android.widget.CheckedTextView（lib owner）。
 *
 * <p>只为让真实布局 inflate 出与直装一致的视图树：测量/布局复用
 * {@link TextView} 的既有语义，绘制仍由宿主按场景节点完成。
 */
public class CheckedTextView extends TextView {

    /** AOSP 同形：勾选状态。缺这个字段时 inflate 的 android:checked 写不进来，
     *  场景导出端也就取不到值，宿主侧永远显示未勾选。 */
    protected boolean mChecked;

    public void setChecked(boolean checked) {
        if (mChecked != checked) {
            mChecked = checked;
            refreshDrawableState();
            invalidate();
            requestLayout();
        }
    }

    public boolean isChecked() {
        return mChecked;
    }

    public void toggle() {
        setChecked(!mChecked);
    }

    public CheckedTextView(Context context) {
        super(context);
        setTextColor(0xFF1C1C1C);
    }

    public CheckedTextView(Context context, AttributeSet attrs) {
        super(context, attrs);
        setTextColor(0xFF1C1C1C);
    }

    public CheckedTextView(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
        setTextColor(0xFF1C1C1C);
    }

    public CheckedTextView(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
        setTextColor(0xFF1C1C1C);
    }
}
