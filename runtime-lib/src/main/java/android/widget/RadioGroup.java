package android.widget;

import android.content.Context;

/**
 * Guest 侧 android.widget.RadioGroup（lib owner）。
 *
 * <p>状态面 + OnCheckedChangeListener。
 */
public class RadioGroup extends LinearLayout {

    public RadioGroup(Context context) {
        super(context);
    }

    public RadioGroup(Context context, android.util.AttributeSet attrs) {
        super(context, attrs);
    }

    public RadioGroup(Context context, android.util.AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public RadioGroup(Context context, android.util.AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    public interface OnCheckedChangeListener {
        void onCheckedChanged(RadioGroup group, int checkedId);
    }

    private OnCheckedChangeListener mOnCheckedChangeListener;

    public void setOnCheckedChangeListener(OnCheckedChangeListener listener) {
        mOnCheckedChangeListener = listener;
    }

    public void check(int id) {
    }

    public int getCheckedRadioButtonId() {
        return -1;
    }

    public void clearCheck() {
    }
}
