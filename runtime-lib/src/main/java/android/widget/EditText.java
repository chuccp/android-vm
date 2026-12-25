package android.widget;

import android.content.Context;
import android.graphics.drawable.ColorDrawable;
import android.util.AttributeSet;

/**
 * Guest 侧 android.widget.EditText（lib owner）。
 *
 * <p>继承 TextView 的文本状态面，只补可编辑相关状态。真正的输入控件由 UI 桥接
 * 在宿主侧物化（scene_protocol 的 IsEditableView 按类名后缀识别 EditText）。
 */
public class EditText extends TextView {

    /** 平台 Material 文本框的最小高度（48dp），按密度换算成像素后缓存。 */
    private int mMinHeightPx = -1;
    private int mInputType;
    private boolean mSingleLine;
    private boolean mEnabled = true;

    public EditText(Context context) {
        super(context);
        applyDefaultTextColor();
    }

    @Override
    public void setHint(int resid) {
        super.setHint(resid);
    }

    public EditText(Context context, AttributeSet attrs) {
        super(context, attrs);
        applyDefaultTextColor();
    }

    public EditText(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
        applyDefaultTextColor();
    }

    public EditText(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
        applyDefaultTextColor();
    }

    /** 输入框的主题默认文本色（直装实测 #202020，区别于普通 TextView 的 #717272）。 */
    private void applyDefaultTextColor() {
        setTextColor(0xFF202020);
        // AOSP 的 EditText 由主题 editTextStyle 提供非 null 背景（9-patch/ripple）。
        // 运行时主题未携带该 drawable 时补一个透明 ColorDrawable，保证
        // View.getBackground() 对 EditText 恒非 null（RN 的 underlineColorAndroid
        // 等属性 setter 直接对 getBackground() 调 getConstantState/setColorFilter）。
        if (getBackground() == null) setBackground(new ColorDrawable(0));
    }

    /**
     * 量测：在 TextView 的文本度量之上补平台文本框的高度下限。
     *
     * <p>AOSP 的 EditText 高度来自主题背景 9-patch（Material 文本框 48dp），
     * 文本只占中间一行。guest 侧没有背景 drawable，TextView.onMeasure 只按
     * 一行字高算，于是同一个字段直装 142px、桥接只有 57px：下划线紧贴文字，
     * 整块输入框看起来"被压扁"。这里按 48dp 兜住下限（1080×1920/3.0 下即
     * 144px，直装实测 142px）。
     *
     * <p>但 XML 显式写了内距时直装并不套这个下限：组件实验室的
     * MultiAutoCompleteTextView（padding 6dp + 14sp）直装 98px = 36 + 62，
     * 套 48dp 下限会变成 144px，整段布局比直装高 46px。因此只有"无显式内距"
     * 时才补下限。
     */
    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        super.onMeasure(widthMeasureSpec, heightMeasureSpec);
        if (getPaddingTop() + getPaddingBottom() > 0) return;
        if (mMinHeightPx < 0) {
            android.content.res.Resources resources = getResources();
            float density = resources == null
                    ? 3.0f : resources.getDisplayMetrics().density;
            mMinHeightPx = (int) (48 * density + 0.5f);
        }
        if (getMeasuredHeight() >= mMinHeightPx) return;
        final int heightMode = MeasureSpec.getMode(heightMeasureSpec);
        final int heightSize = MeasureSpec.getSize(heightMeasureSpec);
        int height = mMinHeightPx;
        if (heightMode == MeasureSpec.AT_MOST) {
            height = Math.min(height, heightSize);
        } else if (heightMode == MeasureSpec.EXACTLY) {
            height = heightSize;
        }
        setMeasuredDimension(getMeasuredWidth(), Math.max(height, getMeasuredHeight()));
    }

    /**
     * AOSP EditText 把 getText() 收窄为 Editable（API 28+ Build 检查走这里）；
     * android.jar 的 EditText 也声明了 Editable getText()，因此 API stub 层会
     * 给 lib 的 EditText 补一个返回 null 的 Editable getText() 桩，覆盖掉
     * TextView.getText() 的 Java 实现（AppCompatEditText.getText() 直接调用
     * super.getText() 得到 null，GlobalPhoneEditText.getNumber() 随即 NPE）。
     * 这里补上真正的 Editable 返回，避免 stub 遮蔽继承实现。
     */
    @Override
    public android.text.Editable getText() {
        CharSequence text = super.getText();
        if (text instanceof android.text.Editable) {
            return (android.text.Editable) text;
        }
        return new android.text.SpannableStringBuilder(text == null ? "" : text.toString());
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

    @Override
    public void setSelection(int index) {
        super.setSelection(index);
    }

    @Override
    public int getSelectionStart() {
        return super.getSelectionStart();
    }

    @Override
    public int getSelectionEnd() {
        return super.getSelectionEnd();
    }

    @Override
    public void extendSelection(int index) {
        super.extendSelection(index);
    }

    public void setCursorVisible(boolean visible) {
    }
}
