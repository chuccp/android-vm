package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.View;

/** Guest progress state; host View materialization renders the indicator. */
public class ProgressBar extends View {
    private int mProgress;
    private int mMax = 100;
    private int mMin;
    private boolean mIndeterminate;

    public ProgressBar(Context context) {
        super(context);
        VmWidgets.initProgressBar(this);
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
        mProgress = Math.max(0, Math.min(progress, mMax));
    }

    public synchronized int getProgress() {
        return mProgress;
    }

    public synchronized void setMax(int max) {
        if (max < 0) max = 0;
        mMax = max;
        if (mProgress > max) mProgress = max;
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

    public void setIndeterminate(boolean indeterminate) {
        mIndeterminate = indeterminate;
    }

    public boolean isIndeterminate() {
        return mIndeterminate;
    }
}
