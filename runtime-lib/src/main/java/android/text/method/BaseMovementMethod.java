package android.text.method;

import android.graphics.Rect;
import android.os.Parcelable;
import android.text.Spannable;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.widget.TextView;

/**
 * AOSP android.text.method.BaseMovementMethod：MovementMethod 的默认实现基类。
 *
 * <p>默认全部不消费（返回 false / null），子类按需覆写。
 */
public abstract class BaseMovementMethod implements MovementMethod {

    @Override
    public void initialize(TextView widget, Spannable text) {
    }

    @Override
    public boolean onKeyDown(TextView widget, Spannable text, int keyCode, KeyEvent event) {
        return false;
    }

    @Override
    public boolean onKeyUp(TextView widget, Spannable text, int keyCode, KeyEvent event) {
        return false;
    }

    @Override
    public boolean onTrackballEvent(TextView widget, Spannable text, MotionEvent event) {
        return false;
    }

    @Override
    public boolean onTouchEvent(TextView widget, Spannable text, MotionEvent event) {
        return false;
    }

    @Override
    public boolean canSelectArbitrarily() {
        return false;
    }

    @Override
    public void onFocusChanged(TextView view, Spannable text, int focusDirection,
                               Rect previouslyFocusedRect) {
    }

    @Override
    public boolean onGenericMotionEvent(TextView widget, Spannable text, MotionEvent event) {
        return false;
    }

    @Override
    public Parcelable onSaveInstanceState(TextView widget, Spannable text) {
        return null;
    }

    @Override
    public void onRestoreInstanceState(TextView widget, Spannable text, Parcelable state) {
    }
}
