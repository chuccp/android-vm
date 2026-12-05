package android.view;

import android.graphics.Rect;
import android.view.accessibility.AccessibilityNodeInfo;

/** Redirects touches in an expanded bounds area to a delegate view. */
public class TouchDelegate {
    public static final int ABOVE = 1;
    public static final int BELOW = 2;
    public static final int TO_LEFT = 4;
    public static final int TO_RIGHT = 8;

    private final Rect bounds;
    private final View delegateView;
    private boolean delegateTargeted;

    public TouchDelegate(Rect bounds, View delegateView) {
        this.bounds = new Rect(bounds);
        this.delegateView = delegateView;
    }

    public boolean onTouchEvent(MotionEvent event) {
        float x = event.getX();
        float y = event.getY();
        boolean within = bounds.contains((int) x, (int) y);
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                delegateTargeted = within;
                if (!within) return false;
                break;
            case MotionEvent.ACTION_MOVE:
                if (!delegateTargeted) return false;
                break;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_CANCEL:
                if (!delegateTargeted) return false;
                delegateTargeted = false;
                break;
            default:
                return false;
        }
        event.offsetLocation(bounds.left, bounds.top);
        boolean handled = delegateView.dispatchTouchEvent(event);
        event.offsetLocation(-bounds.left, -bounds.top);
        return handled;
    }

    public boolean onTouchExplorationHoverEvent(MotionEvent event) {
        if (!bounds.contains((int) event.getX(), (int) event.getY())) return false;
        event.offsetLocation(bounds.left, bounds.top);
        boolean handled = delegateView.dispatchGenericMotionEvent(event);
        event.offsetLocation(-bounds.left, -bounds.top);
        return handled;
    }

    public AccessibilityNodeInfo.TouchDelegateInfo getTouchDelegateInfo() {
        return null;
    }
}
