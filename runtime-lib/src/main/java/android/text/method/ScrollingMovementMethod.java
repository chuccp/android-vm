package android.text.method;

import android.text.Spannable;
import android.view.MotionEvent;
import android.widget.TextView;

/**
 * AOSP android.text.method.ScrollingMovementMethod：拖动滚动的移动方法。
 *
 * <p>VM 能力边界：文本滚动由宿主控件承接，guest 侧没有逐帧滚动动画状态机，
 * 因此触摸不消费（返回 false），不伪造滚动位置。
 */
public class ScrollingMovementMethod extends BaseMovementMethod {

    private static ScrollingMovementMethod sInstance;

    public static MovementMethod getInstance() {
        if (sInstance == null) sInstance = new ScrollingMovementMethod();
        return sInstance;
    }

    @Override
    public boolean onTouchEvent(TextView widget, Spannable text, MotionEvent event) {
        return super.onTouchEvent(widget, text, event);
    }

    @Override
    public boolean canSelectArbitrarily() {
        return false;
    }
}
