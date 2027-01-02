package android.widget;

import android.content.Context;

/**
 * Guest 侧 android.widget.Chronometer（lib owner）。
 *
 * <p>状态面 + OnChronometerTickListener。
 *
 * <p>AOSP 的 Chronometer 自己生成文本：{@code setBase} / {@code setFormat} 都会
 * 立即 {@code updateText()}，文本是 {@code DateUtils.formatElapsedTime} 的
 * "MM:SS" 再套进 format 的 {@code %s}。此前 setFormat 是空实现、setBase 只存
 * 字段，节点文本恒为空：组件实验室页那一行在直装是 "Chronometer 00:05"，
 * 桥接侧只剩一块空白。
 */
public class Chronometer extends TextView {

    public Chronometer(Context context) {
        super(context);
        initBase();
    }

    public Chronometer(Context context, android.util.AttributeSet attrs) {
        super(context, attrs);
        initBase();
    }

    public Chronometer(Context context, android.util.AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
        initBase();
    }

    public Chronometer(Context context, android.util.AttributeSet attrs, int defStyleAttr,
                       int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
        initBase();
    }

    /** AOSP 构造期：以当前 elapsedRealtime 为 base 并立即写出 00:00。 */
    private void initBase() {
        mBase = android.os.SystemClock.elapsedRealtime();
        mLastSeconds = -1;
        updateText();
    }

    public interface OnChronometerTickListener {
        void onChronometerTick(Chronometer chronometer);
    }

    private OnChronometerTickListener mOnChronometerTickListener;
    private long mBase;
    private boolean mStarted;
    private String mFormat;
    /** 上一次写进文本的秒数：避免测量期反复 setText 触发 requestLayout。 */
    private long mLastSeconds = -1;

    public void setOnChronometerTickListener(OnChronometerTickListener listener) {
        mOnChronometerTickListener = listener;
    }

    public void setBase(long base) {
        mBase = base;
        mLastSeconds = -1;
        dispatchChronometerTick();
        updateText();
    }

    public long getBase() {
        return mBase;
    }

    public void start() {
        mStarted = true;
        updateText();
    }

    public void stop() {
        mStarted = false;
        updateText();
    }

    public void setFormat(String format) {
        mFormat = format;
        mLastSeconds = -1;
        updateText();
    }

    public String getFormat() {
        return mFormat;
    }

    public boolean isStarted() {
        return mStarted;
    }

    /** AOSP 同形：每秒回调一次监听器（未 start 时不回调）。 */
    private void dispatchChronometerTick() {
        if (mOnChronometerTickListener != null) {
            mOnChronometerTickListener.onChronometerTick(this);
        }
    }

    /**
     * 按 base 与当前 elapsedRealtime 生成文本。
     *
     * <p>已 start 时每次测量都刷新（宿主按帧驱动，没有独立 tick 定时器），
     * 未 start 时与 AOSP 一致只反映设置时刻的差值。
     */
    private void updateText() {
        long elapsed = android.os.SystemClock.elapsedRealtime() - mBase;
        if (elapsed < 0) elapsed = 0;
        final long seconds = elapsed / 1000L;
        if (seconds == mLastSeconds) return;
        mLastSeconds = seconds;
        setText(applyFormat(formatElapsed(elapsed)));
    }

    /** AOSP DateUtils.formatElapsedTime 口径：H:MM:SS 或 MM:SS（分秒都补两位）。 */
    private static String formatElapsed(long elapsedMillis) {
        long totalSeconds = elapsedMillis / 1000L;
        long hours = totalSeconds / 3600L;
        long minutes = (totalSeconds / 60L) % 60L;
        long seconds = totalSeconds % 60L;
        StringBuilder builder = new StringBuilder();
        if (hours > 0) builder.append(hours).append(':');
        if (minutes < 10) builder.append('0');
        builder.append(minutes).append(':');
        if (seconds < 10) builder.append('0');
        builder.append(seconds);
        return builder.toString();
    }

    /** AOSP 用 String.format(format, elapsed)；这里只做 %s 替换（guest 无 Formatter）。 */
    private String applyFormat(String elapsed) {
        if (mFormat == null || mFormat.length() == 0) return elapsed;
        final int marker = mFormat.indexOf("%s");
        if (marker < 0) return mFormat;
        return mFormat.substring(0, marker) + elapsed + mFormat.substring(marker + 2);
    }

    @Override
    protected void onFinishInflate() {
        super.onFinishInflate();
        // inflate 的属性施加晚于构造器：在属性全部落地后再按 AOSP 构造尾
        // 语义写出当前 elapsed 文本（覆盖布局里的静态 android:text）。
        initBase();
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        if (mStarted) updateText();
        super.onMeasure(widthMeasureSpec, heightMeasureSpec);
    }
}
