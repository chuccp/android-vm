package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.View;

/**
 * Guest 侧 android.widget.ProgressBar（lib owner）。
 *
 * <p>只保留进度状态面；真实控件由 UI 桥接在宿主侧物化。
 */
public class ProgressBar extends View {

    private int mProgress;
    private int mMax = 100;
    private boolean mIndeterminate;
    private int mSecondaryProgress;
    private android.graphics.drawable.Drawable mProgressDrawable;
    private android.graphics.drawable.Drawable mIndeterminateDrawable;
    private android.content.res.ColorStateList mProgressTintList;
    private android.content.res.ColorStateList mProgressBackgroundTintList;
    private android.graphics.PorterDuff.Mode mProgressTintMode;
    private android.graphics.PorterDuff.Mode mProgressBackgroundTintMode;

    public ProgressBar(Context context) {
        super(context);
    }

    public ProgressBar(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public ProgressBar(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public ProgressBar(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    public void setProgress(int progress) {
        mProgress = progress;
        invalidate();
    }

    public int getProgress() {
        return mProgress;
    }

    public void setSecondaryProgress(int secondaryProgress) {
        mSecondaryProgress = secondaryProgress;
    }

    public int getSecondaryProgress() {
        return mSecondaryProgress;
    }

    public void setMax(int max) {
        mMax = max <= 0 ? 1 : max;
    }

    public int getMax() {
        return mMax;
    }

    public void setIndeterminate(boolean indeterminate) {
        mIndeterminate = indeterminate;
    }

    public boolean isIndeterminate() {
        return mIndeterminate;
    }

    public void setProgressDrawable(android.graphics.drawable.Drawable drawable) {
        if (mProgressDrawable == drawable) return;
        mProgressDrawable = drawable;
        if (drawable != null) drawable.setCallback(this);
        invalidate();
    }

    public android.graphics.drawable.Drawable getProgressDrawable() {
        if (mProgressDrawable == null) {
            mProgressDrawable = createDefaultProgressDrawable();
        }
        return mProgressDrawable;
    }

    public void setIndeterminateDrawable(android.graphics.drawable.Drawable drawable) {
        mIndeterminateDrawable = drawable;
        if (drawable != null) drawable.setCallback(this);
        invalidate();
    }

    public android.graphics.drawable.Drawable getIndeterminateDrawable() {
        return mIndeterminateDrawable;
    }

    public void setProgressTintList(android.content.res.ColorStateList tint) {
        mProgressTintList = tint;
        invalidate();
    }

    public android.content.res.ColorStateList getProgressTintList() {
        return mProgressTintList;
    }

    public void setProgressTintMode(android.graphics.PorterDuff.Mode tintMode) {
        mProgressTintMode = tintMode;
    }

    public android.graphics.PorterDuff.Mode getProgressTintMode() {
        return mProgressTintMode;
    }

    public void setProgressBackgroundTintList(android.content.res.ColorStateList tint) {
        mProgressBackgroundTintList = tint;
    }

    public android.content.res.ColorStateList getProgressBackgroundTintList() {
        return mProgressBackgroundTintList;
    }

    public void setProgressBackgroundTintMode(android.graphics.PorterDuff.Mode tintMode) {
        mProgressBackgroundTintMode = tintMode;
    }

    public android.graphics.PorterDuff.Mode getProgressBackgroundTintMode() {
        return mProgressBackgroundTintMode;
    }

    private android.graphics.drawable.Drawable createDefaultProgressDrawable() {
        float density = 1f;
        if (getContext() != null && getContext().getResources() != null
                && getContext().getResources().getDisplayMetrics() != null) {
            density = getContext().getResources().getDisplayMetrics().density;
        }
        if (density <= 0f) density = 1f;
        int trackHeight = Math.max(2, Math.round(4f * density));
        android.graphics.drawable.GradientDrawable background =
                new android.graphics.drawable.GradientDrawable();
        background.setShape(android.graphics.drawable.GradientDrawable.RECTANGLE);
        background.setColor(0x33000000);
        background.setCornerRadius(trackHeight * 0.5f);
        background.setSize(100, trackHeight);
        android.graphics.drawable.GradientDrawable secondary =
                new android.graphics.drawable.GradientDrawable();
        secondary.setShape(android.graphics.drawable.GradientDrawable.RECTANGLE);
        secondary.setColor(0x55FFFFFF);
        secondary.setCornerRadius(trackHeight * 0.5f);
        secondary.setSize(100, trackHeight);
        android.graphics.drawable.GradientDrawable progress =
                new android.graphics.drawable.GradientDrawable();
        progress.setShape(android.graphics.drawable.GradientDrawable.RECTANGLE);
        progress.setColor(0xFFFFFFFF);
        progress.setCornerRadius(trackHeight * 0.5f);
        progress.setSize(100, trackHeight);
        android.graphics.drawable.LayerDrawable layers =
                new android.graphics.drawable.LayerDrawable(
                        new android.graphics.drawable.Drawable[] {background, secondary, progress});
        layers.setId(0, android.R.id.background);
        layers.setId(1, android.R.id.secondaryProgress);
        layers.setId(2, android.R.id.progress);
        layers.setCallback(this);
        return layers;
    }

    public void incrementProgressBy(int diff) {
        mProgress += diff;
    }

    public void incrementSecondaryProgressBy(int diff) {
        mSecondaryProgress += diff;
    }
}
