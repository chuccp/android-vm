package android.widget;

import android.content.Context;
import android.util.AttributeSet;
/**
 * Guest 侧 android.widget.TableRow（lib owner）。
 *
 * <p>只为让真实布局 inflate 出与直装一致的视图树：测量/布局复用
 * {@link LinearLayout} 的既有语义，绘制仍由宿主按场景节点完成。
 */
public class TableRow extends LinearLayout {

    public TableRow(Context context) {
        super(context);
    }

    public TableRow(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public TableRow(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public TableRow(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }
}
