package android.widget;

import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.PorterDuff;
import android.graphics.drawable.Drawable;
import android.util.AttributeSet;
import android.view.View;

/** Guest progress state; host View materialization renders the indicator. */
public class ProgressBar extends View {
    private int mProgress;
    private int mSecondaryProgress;
    private int mMax = 100;
    private int mMin;
    private boolean mIndeterminate;

    public ProgressBar(Context context) {
        super(context);
    }

    public ProgressBar(Context context, AttributeSet attrs) {
        this(context);
    }

    public ProgressBar(Context context, AttributeSet attrs, int defStyleAttr) {
        this(context);
    }

    public ProgressBar(Context context, AttributeSet attrs, int defStyleAttr,
                       int defStyleRes) {
        this(context);
    }

    public synchronized void setProgress(int progress) {
        setProgress(progress, false);
    }

    public synchronized void setProgress(int progress, boolean animate) {
        int clamped = Math.max(mMin, Math.min(progress, mMax));
        if (mProgress == clamped) return;
        mProgress = clamped;
        invalidate();
    }

    public synchronized int getProgress() {
        return mProgress;
    }

    public synchronized void setMax(int max) {
        if (max < 0) max = 0;
        mMax = max;
        if (mProgress > max) mProgress = max;
        if (mSecondaryProgress > max) mSecondaryProgress = max;
    }

    public synchronized int getMax() {
        return mMax;
    }

    public synchronized void setMin(int min) {
        if (min < 0) min = 0;
        mMin = Math.min(min, mMax);
        if (mProgress < mMin) mProgress = mMin;
    }

    public synchronized int getMin() {
        return mMin;
    }

    public synchronized void setSecondaryProgress(int secondaryProgress) {
        mSecondaryProgress = Math.max(mMin, Math.min(secondaryProgress, mMax));
        invalidate();
    }

    public synchronized int getSecondaryProgress() {
        return mSecondaryProgress;
    }

    public synchronized void incrementProgressBy(int diff) {
        setProgress(mProgress + diff);
    }

    public synchronized void incrementSecondaryProgressBy(int diff) {
        setSecondaryProgress(mSecondaryProgress + diff);
    }

    public void setIndeterminate(boolean indeterminate) {
        mIndeterminate = indeterminate;
    }

    public boolean isIndeterminate() {
        return mIndeterminate;
    }

    public void setProgressDrawable(Drawable d) {
    }

    public Drawable getProgressDrawable() {
        return null;
    }

    public void setIndeterminateDrawable(Drawable d) {
    }

    public Drawable getIndeterminateDrawable() {
        return null;
    }

    public void setProgressTintList(ColorStateList tint) {
    }

    public void setProgressTintMode(PorterDuff.Mode tintMode) {
    }

    public void setProgressBackgroundTintList(ColorStateList tint) {
    }

    public void setProgressBackgroundTintMode(PorterDuff.Mode tintMode) {
    }
}
