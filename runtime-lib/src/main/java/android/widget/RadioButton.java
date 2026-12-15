package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.ViewParent;
/**
 * Guest 侧 android.widget.RadioButton（lib owner）。
 *
 * <p>只为让真实布局 inflate 出与直装一致的视图树：测量/布局复用
 * {@link CompoundButton} 的既有语义，绘制仍由宿主按场景节点完成。
 */
public class RadioButton extends CompoundButton {

    public RadioButton(Context context) {
        super(context);
        setAllCaps(false);
        clearButtonMetrics();
    }

    public RadioButton(Context context, AttributeSet attrs) {
        super(context, attrs);
        setAllCaps(false);
        clearButtonMetrics();
    }

    public RadioButton(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
        setAllCaps(false);
        clearButtonMetrics();
    }

    public RadioButton(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
        setAllCaps(false);
        clearButtonMetrics();
    }

    private void clearButtonMetrics() {
        setMinimumWidth(0);
        setMinimumHeight(0);
    }

    /** AOSP 语义：已选中的 RadioButton 再次点击不会取消选中。 */
    @Override
    public void toggle() {
        if (!isChecked()) super.toggle();
    }

    @Override
    public void setChecked(boolean checked) {
        if (isChecked() == checked) return;
        super.setChecked(checked);
        if (!checked) return;
        ViewParent parent = getParent();
        if (parent instanceof RadioGroup) {
            ((RadioGroup) parent).onRadioButtonChecked(this);
        }
    }
}
