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

    /** AOSP 同形：按当前时区/格式刷新文本（真实时钟面由宿主承接，这里保持契约）。 */
    public void refreshTime() {
    }
}
