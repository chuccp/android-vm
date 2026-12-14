package android.widget;

import android.content.Context;
import android.view.View;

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
    private boolean mProtectFromCheckedChange;
    private int mCheckedId = -1;

    public void setOnCheckedChangeListener(OnCheckedChangeListener listener) {
        mOnCheckedChangeListener = listener;
    }

    public void check(int id) {
        if (id != -1 && id == getCheckedRadioButtonId()) return;
        mProtectFromCheckedChange = true;
        for (int i = 0; i < getChildCount(); i++) {
            View child = getChildAt(i);
            if (!(child instanceof RadioButton)) continue;
            RadioButton radio = (RadioButton) child;
            if (child.getId() == id) {
                if (!radio.isChecked()) radio.setChecked(true);
            } else if (radio.isChecked()) {
                radio.setChecked(false);
            }
        }
        mProtectFromCheckedChange = false;
        mCheckedId = id;
        if (mOnCheckedChangeListener != null) {
            mOnCheckedChangeListener.onCheckedChanged(this, mCheckedId);
        }
    }

    public int getCheckedRadioButtonId() {
        if (mCheckedId != -1) return mCheckedId;
        for (int i = 0; i < getChildCount(); i++) {
            View child = getChildAt(i);
            if (child instanceof RadioButton
                    && ((RadioButton) child).isChecked()) {
                mCheckedId = child.getId();
                break;
            }
        }
        return mCheckedId;
    }

    public void clearCheck() {
        if (getCheckedRadioButtonId() == -1) return;
        mProtectFromCheckedChange = true;
        for (int i = 0; i < getChildCount(); i++) {
            View child = getChildAt(i);
            if (child instanceof RadioButton
                    && ((RadioButton) child).isChecked()) {
                ((RadioButton) child).setChecked(false);
            }
        }
        mProtectFromCheckedChange = false;
        mCheckedId = -1;
        if (mOnCheckedChangeListener != null) {
            mOnCheckedChangeListener.onCheckedChanged(this, -1);
        }
    }

    /** Called by RadioButton when it becomes checked (including host semantics). */
    void onRadioButtonChecked(RadioButton button) {
        if (mProtectFromCheckedChange) return;
        mProtectFromCheckedChange = true;
        for (int i = 0; i < getChildCount(); i++) {
            View child = getChildAt(i);
            if (!(child instanceof RadioButton) || child == button) continue;
            RadioButton other = (RadioButton) child;
            if (other.isChecked()) other.setChecked(false);
        }
        mProtectFromCheckedChange = false;
        int id = button.getId();
        if (mCheckedId != id) {
            mCheckedId = id;
            if (mOnCheckedChangeListener != null) {
                mOnCheckedChangeListener.onCheckedChanged(this, mCheckedId);
            }
        }
    }
}
