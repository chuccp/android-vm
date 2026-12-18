package android.text.method;

import android.text.Layout;
import android.text.Spannable;
import android.text.style.ClickableSpan;
import android.view.MotionEvent;
import android.widget.TextView;

/**
 * AOSP android.text.method.LinkMovementMethod：可点击区间（ClickableSpan）的移动方法。
 *
 * <p>触摸按 AOSP 处理：DOWN/UP 时用 {@link TextView#getLayout()} 把坐标映射成文本偏移，
 * 命中 {@link ClickableSpan} 则 UP 时回调 {@code onClick}。选区高亮（Selection）本 VM
 * 未实现，DOWN 只消费事件不改选区。
 */
public class LinkMovementMethod extends ScrollingMovementMethod {

    private static LinkMovementMethod sInstance;

    public static MovementMethod getInstance() {
        if (sInstance == null) sInstance = new LinkMovementMethod();
        return sInstance;
    }

    @Override
    public boolean onTouchEvent(TextView widget, Spannable buffer, MotionEvent event) {
        if (widget == null || buffer == null || event == null) {
            return super.onTouchEvent(widget, buffer, event);
        }
        int action = event.getAction();
        if (action != MotionEvent.ACTION_DOWN && action != MotionEvent.ACTION_UP) {
            return super.onTouchEvent(widget, buffer, event);
        }
        Layout layout = widget.getLayout();
        if (layout == null) return super.onTouchEvent(widget, buffer, event);

        int x = (int) event.getX() - widget.getPaddingLeft() + widget.getScrollX();
        int y = (int) event.getY() - widget.getPaddingTop() + widget.getScrollY();
        int line = layout.getLineForVertical(y);
        int off = layout.getOffsetForHorizontal(line, x);
        int end = Math.min(off + 1, buffer.length());
        ClickableSpan[] links = buffer.getSpans(off, Math.max(end, off), ClickableSpan.class);
        if (links == null || links.length == 0) {
            return super.onTouchEvent(widget, buffer, event);
        }
        if (action == MotionEvent.ACTION_UP) {
            links[0].onClick(widget);
        }
        return true;
    }
}
