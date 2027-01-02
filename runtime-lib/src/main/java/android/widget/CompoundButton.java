package android.widget;

import android.content.Context;
import android.graphics.drawable.Drawable;
import android.util.AttributeSet;

/**
 * Guest 侧 android.widget.CompoundButton（lib owner）。
 *
 * <p>只保留勾选状态与监听器登记；真实控件由 UI 桥接在宿主侧物化。
 */
public abstract class CompoundButton extends Button {

    /** AOSP 同形：勾选变化监听器。 */
    public interface OnCheckedChangeListener {
        void onCheckedChanged(CompoundButton buttonView, boolean isChecked);
    }

    private boolean mChecked;
    private OnCheckedChangeListener mOnCheckedChangeListener;

    public CompoundButton(Context context) {
        super(context);
    }

    public CompoundButton(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public CompoundButton(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public CompoundButton(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    private CharSequence mTextOn = "";
    private CharSequence mTextOff = "";

    /** AOSP 同形：开关两态文案（ToggleButton 继承使用）。 */
    public void setTextOn(CharSequence textOn) {
        mTextOn = textOn == null ? "" : textOn;
    }

    public CharSequence getTextOn() {
        return mTextOn;
    }

    public void setTextOff(CharSequence textOff) {
        mTextOff = textOff == null ? "" : textOff;
    }

    public CharSequence getTextOff() {
        return mTextOff;
    }

    public void setChecked(boolean checked) {
        if (mChecked == checked) return;
        mChecked = checked;
        if (mOnCheckedChangeListener != null) {
            mOnCheckedChangeListener.onCheckedChanged(this, mChecked);
        }
    }

    public boolean isChecked() {
        return mChecked;
    }

    public void toggle() {
        setChecked(!mChecked);
    }

    /**
     * AOSP 语义：CompoundButton 的点击本身承载 toggle，再交给 View 派发
     * OnClickListener。宿主语义点击最终也走这里，不能只依赖 OnClickListener
     * （CheckBox/Switch 常只挂 OnCheckedChangeListener）。
     */
    @Override
    public boolean performClick() {
        if (!isEnabled()) return false;
        toggle();
        return super.performClick();
    }

    public void setOnCheckedChangeListener(OnCheckedChangeListener listener) {
        mOnCheckedChangeListener = listener;
    }

    /** AOSP 同形：android:button 指定的勾选控件 drawable。 */
    private Drawable mButtonDrawable;
    private int mButtonResource;

    public void setButtonDrawable(Drawable drawable) {
        if (mButtonDrawable != drawable) {
            mButtonDrawable = drawable;
            if (drawable == null) mButtonResource = 0;
            requestLayout();
            invalidate();
        }
    }

    public void setButtonDrawable(int resId) {
        mButtonResource = resId;
        Drawable drawable = resId == 0 ? null : getContext().getDrawable(resId);
        setButtonDrawable(drawable);
        mButtonResource = resId;
    }

    public Drawable getButtonDrawable() {
        return mButtonDrawable;
    }

    /** 主题默认 button drawable 的边长（CheckBox/RadioButton 为 32dp）。 */
    protected int getDefaultButtonDrawableSize() {
        return 0;
    }

    private int buttonDrawableWidth() {
        if (mButtonDrawable != null) {
            int intrinsic = mButtonDrawable.getIntrinsicWidth();
            if (intrinsic > 0) return intrinsic;
        }
        return getDefaultButtonDrawableSize();
    }

    /** AOSP CompoundButton.onMeasure：button drawable 与文字内容横向并列。 */
    @Override
    protected int getExtraContentWidth() {
        int width = buttonDrawableWidth();
        if (width > 0) width += Math.max(0, getCompoundDrawablePadding());
        return width;
    }

    /** AOSP CompoundButton.onMeasure：行高取文字与 button drawable 的较大值。 */
    @Override
    protected int getExtraContentHeight() {
        if (mButtonDrawable != null) {
            int intrinsic = mButtonDrawable.getIntrinsicHeight();
            if (intrinsic > 0) return intrinsic;
        }
        return getDefaultButtonDrawableSize();
    }

    /** CompoundButton 体系不继承 Button 的 88/48dp 下限与 13dp 填充。 */
    protected void resetCompoundButtonMetrics() {
        setMinimumWidth(0);
        setMinimumHeight(0);
        setPadding(0, 0, 0, 0);
        setGravity(android.view.Gravity.START | android.view.Gravity.CENTER_VERTICAL);
        setTypeface(android.graphics.Typeface.DEFAULT);
    }
}
