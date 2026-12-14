package android.widget;

import android.content.Context;
import android.util.AttributeSet;
/**
 * Guest 侧 android.widget.TextClock（lib owner）。
 *
 * <p>只为让真实布局 inflate 出与直装一致的视图树：测量/布局复用
 * {@link TextView} 的既有语义，绘制仍由宿主按场景节点完成。
 */
public class TextClock extends TextView {

    public TextClock(Context context) {
        super(context);
    }

    public TextClock(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public TextClock(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public TextClock(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    private CharSequence mFormat24Hour;
    private CharSequence mFormat12Hour;
    private String mTimeZone;

    public void setFormat24Hour(CharSequence format) {
        mFormat24Hour = format;
    }

    public CharSequence getFormat24Hour() {
        return mFormat24Hour;
    }

    public void setFormat12Hour(CharSequence format) {
        mFormat12Hour = format;
    }

    public CharSequence getFormat12Hour() {
        return mFormat12Hour;
    }

    public void setTimeZone(String timeZone) {
        mTimeZone = timeZone;
    }

    public String getTimeZone() {
        return mTimeZone;
    }

    public void set24HourModeEnabled(boolean show24HourMode) {
    }

    public boolean is24HourModeEnabled() {
        return true;
    }

    public void setShowCurrentTime(boolean showTime) {
    }

    /**
     * 按当前时间刷新文本。
     *
     * <p>AOSP 的 TextClock 自己就是一个时间格式化器：布局里只有 wrap_content，
     * 文本由控件填。此前这里什么都不做，节点文本为空、行高塌掉，直装里那一行
     * "09:44" 在桥接侧就是一片空白（页尾看着像内容缺失）。
     */
    public void refreshTime() {
        java.text.SimpleDateFormat format = new java.text.SimpleDateFormat("HH:mm",
                java.util.Locale.US);
        if (mTimeZone != null) {
            format.setTimeZone(java.util.TimeZone.getTimeZone(mTimeZone));
        }
        setText(format.format(new java.util.Date()));
        mTimeFilled = true;
    }

    private boolean mTimeFilled;

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        if (!mTimeFilled && (getText() == null || getText().length() == 0)) {
            refreshTime();
        }
        super.onMeasure(widthMeasureSpec, heightMeasureSpec);
    }
}
