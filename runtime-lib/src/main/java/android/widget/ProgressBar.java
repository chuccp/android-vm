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

    public void setProgressDrawable(Object drawable) {
    }

    public void setIndeterminateDrawable(Object drawable) {
    }

    public void incrementProgressBy(int diff) {
        mProgress += diff;
    }

    public void incrementSecondaryProgressBy(int diff) {
        mSecondaryProgress += diff;
    }
}
