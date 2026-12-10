package android.widget;

import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.PorterDuff;
import android.graphics.drawable.Drawable;
import android.util.AttributeSet;

/**
 * 可选中文本（AOSP android.widget.CheckedTextView 公开面；§31.7 C 档 lib——选中态）。
 */
public class CheckedTextView extends TextView {

    public interface OnCheckedChangeListener {
        void onCheckedChanged(CheckedTextView view, boolean isChecked);
    }

    private boolean mChecked;
    private Drawable mCheckMarkDrawable;
    private ColorStateList mCheckMarkTintList;
    private PorterDuff.Mode mCheckMarkTintMode;
    private OnCheckedChangeListener mOnCheckedChangeListener;

    public CheckedTextView(Context context) {
        super(context);
    }

    public CheckedTextView(Context context, AttributeSet attrs) {
        this(context);
    }

    public CheckedTextView(Context context, AttributeSet attrs, int defStyleAttr) {
        this(context);
    }

    public void setChecked(boolean checked) {
        if (this.mChecked == checked) return;
        this.mChecked = checked;
        refreshDrawableState();
        if (mOnCheckedChangeListener != null) {
            mOnCheckedChangeListener.onCheckedChanged(this, checked);
        }
    }

    public boolean isChecked() {
        return this.mChecked;
    }

    public void toggle() {
        setChecked(!this.mChecked);
    }

    public void setCheckMarkDrawable(int resId) {
        setCheckMarkDrawable(getContext().getDrawable(resId));
    }

    public void setCheckMarkDrawable(Drawable d) {
        this.mCheckMarkDrawable = d;
        applyCheckMarkTint();
        invalidate();
    }

    public Drawable getCheckMarkDrawable() {
        return mCheckMarkDrawable;
    }

    public void setCheckMarkTintList(ColorStateList tint) {
        mCheckMarkTintList = tint;
        applyCheckMarkTint();
    }

    public ColorStateList getCheckMarkTintList() {
        return mCheckMarkTintList;
    }

    public void setCheckMarkTintMode(PorterDuff.Mode tintMode) {
        mCheckMarkTintMode = tintMode;
        applyCheckMarkTint();
    }

    public PorterDuff.Mode getCheckMarkTintMode() {
        return mCheckMarkTintMode;
    }

    public void setOnCheckedChangeListener(OnCheckedChangeListener listener) {
        mOnCheckedChangeListener = listener;
    }

    @Override
    public boolean performClick() {
        toggle();
        return super.performClick();
    }

    private void applyCheckMarkTint() {
        if (mCheckMarkDrawable != null && mCheckMarkTintList != null) {
            mCheckMarkDrawable.setTintList(mCheckMarkTintList);
            if (mCheckMarkTintMode != null) {
                mCheckMarkDrawable.setTintMode(mCheckMarkTintMode);
            }
        }
    }
}
