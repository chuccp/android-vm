package android.text.method;

import android.graphics.Rect;
import android.os.Parcelable;
import android.text.Spannable;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.widget.TextView;

/**
 * AOSP android.text.method.MovementMethod：文本移动/光标/点击处理接口。
 */
public interface MovementMethod {

    void initialize(TextView widget, Spannable text);

    boolean onKeyDown(TextView widget, Spannable text, int keyCode, KeyEvent event);

    boolean onKeyUp(TextView widget, Spannable text, int keyCode, KeyEvent event);

    boolean onTrackballEvent(TextView widget, Spannable text, MotionEvent event);

    boolean onTouchEvent(TextView widget, Spannable text, MotionEvent event);

    boolean canSelectArbitrarily();

    void onFocusChanged(TextView view, Spannable text, int focusDirection,
                        Rect previouslyFocusedRect);

    boolean onGenericMotionEvent(TextView widget, Spannable text, MotionEvent event);

    Parcelable onSaveInstanceState(TextView widget, Spannable text);

    void onRestoreInstanceState(TextView widget, Spannable text, Parcelable state);
}
