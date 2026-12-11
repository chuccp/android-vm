package android.view;

import android.graphics.Rect;

/** Guest touch delegate that forwards in-bounds events to its target View. */
public class TouchDelegate {
    private final Rect mBounds;
    private final View mDelegateView;
    private boolean mDelegateTargeted;

    public TouchDelegate(Rect bounds, View delegateView) {
        mBounds = new Rect(bounds);
        mDelegateView = delegateView;
    }

    public boolean onTouchEvent(MotionEvent event) {
        if (event == null || mDelegateView == null) return false;
        int action = event.getActionMasked();
        float x = event.getX();
        float y = event.getY();
        if (!mDelegateTargeted) {
            if (action != MotionEvent.ACTION_DOWN
                    || !mBounds.contains((int) x, (int) y)) {
                return false;
            }
            mDelegateTargeted = true;
        }
        event.offsetLocation(-mBounds.left, -mBounds.top);
        boolean handled = mDelegateView.dispatchTouchEvent(event);
        event.offsetLocation(mBounds.left, mBounds.top);
        if (action == MotionEvent.ACTION_UP
                || action == MotionEvent.ACTION_CANCEL) {
            mDelegateTargeted = false;
        }
        return handled;
    }
}
