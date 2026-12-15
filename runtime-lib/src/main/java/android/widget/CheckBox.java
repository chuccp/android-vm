package android.widget;

import android.content.Context;
import android.util.AttributeSet;
/**
 * Guest 侧 android.widget.CheckBox（lib owner）。
 *
 * <p>只为让真实布局 inflate 出与直装一致的视图树：测量/布局复用
 * {@link CompoundButton} 的既有语义，绘制仍由宿主按场景节点完成。
 */
public class CheckBox extends CompoundButton {

    public CheckBox(Context context) {
        super(context);
        setAllCaps(false);
        clearButtonMetrics();
    }

    public CheckBox(Context context, AttributeSet attrs) {
        super(context, attrs);
        setAllCaps(false);
        clearButtonMetrics();
    }

    public CheckBox(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
        setAllCaps(false);
        clearButtonMetrics();
    }

    public CheckBox(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
        setAllCaps(false);
        clearButtonMetrics();
    }

    /** 平台 CheckBox 的 Widget.Material.CompoundButton 没有 Button 的 88/48dp 下限。 */
    private void clearButtonMetrics() {
        setMinimumWidth(0);
        setMinimumHeight(0);
    }
}
