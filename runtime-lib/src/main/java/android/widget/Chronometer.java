package android.widget;

import android.content.Context;

/**
 * Guest 侧 android.widget.Chronometer（lib owner）。
 *
 * <p>状态面 + OnChronometerTickListener。
 */
public class Chronometer extends TextView {

    public Chronometer(Context context) {
        super(context);
    }

    public Chronometer(Context context, android.util.AttributeSet attrs) {
        super(context, attrs);
    }

    public Chronometer(Context context, android.util.AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public Chronometer(Context context, android.util.AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    public interface OnChronometerTickListener {
        void onChronometerTick(Chronometer chronometer);
    }

    private OnChronometerTickListener mOnChronometerTickListener;
    private long mBase;
    private boolean mStarted;

    public void setOnChronometerTickListener(OnChronometerTickListener listener) {
        mOnChronometerTickListener = listener;
    }

    public void setBase(long base) {
        mBase = base;
    }

    public long getBase() {
        return mBase;
    }

    public void start() {
        mStarted = true;
    }

    public void stop() {
        mStarted = false;
    }

    public void setFormat(String format) {
    }
}
