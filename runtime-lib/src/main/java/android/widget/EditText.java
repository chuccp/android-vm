package android.widget;

import android.content.Context;
import android.util.AttributeSet;

/**
 * Guest 侧 android.widget.EditText（lib owner）。
 *
 * <p>继承 TextView 的文本状态面，只补可编辑相关状态。真正的输入控件由 UI 桥接
 * 在宿主侧物化（scene_protocol 的 IsEditableView 按类名后缀识别 EditText）。
 */
public class EditText extends TextView {

    private CharSequence mHint = "";
    private int mInputType;
    private boolean mSingleLine;
    private boolean mEnabled = true;

    public EditText(Context context) {
        super(context);
    }

    public EditText(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public EditText(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public EditText(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    @Override
    public void setHint(CharSequence hint) {
        mHint = hint == null ? "" : hint;
    }

    public CharSequence getHint() {
        return mHint;
    }

    public void setInputType(int type) {
        mInputType = type;
    }

    public int getInputType() {
        return mInputType;
    }

    public void setSingleLine(boolean singleLine) {
        mSingleLine = singleLine;
    }

    public void setSingleLine() {
        mSingleLine = true;
    }

    public boolean isSingleLine() {
        return mSingleLine;
    }

    @Override
    public void setEnabled(boolean enabled) {
        mEnabled = enabled;
    }

    @Override
    public boolean isEnabled() {
        return mEnabled;
    }

    public void setSelection(int index) {
    }

    public int getSelectionStart() {
        return 0;
    }

    public int getSelectionEnd() {
        return 0;
    }

    public void extendSelection(int index) {
    }

    public void setCursorVisible(boolean visible) {
    }
}
