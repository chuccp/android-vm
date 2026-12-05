package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.View;
import android.view.ViewGroup;
import android.view.animation.Animation;

/** Base class for widgets that switch among child views. */
public class ViewAnimator extends FrameLayout {
    private int displayedChild;
    private Animation inAnimation;
    private Animation outAnimation;

    public ViewAnimator(Context context) {
        super(context);
    }

    public ViewAnimator(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public ViewAnimator(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public ViewAnimator(Context context, AttributeSet attrs, int defStyleAttr,
                        int defStyleRes) {
        super(context, attrs, defStyleAttr);
    }

    public int getDisplayedChild() {
        return displayedChild;
    }

    public void setDisplayedChild(int whichChild) {
        int count = getChildCount();
        if (count == 0) {
            displayedChild = 0;
            return;
        }
        displayedChild = ((whichChild % count) + count) % count;
        for (int i = 0; i < count; i++) {
            View child = getChildAt(i);
            child.setVisibility(i == displayedChild ? View.VISIBLE : View.GONE);
        }
    }

    public View getCurrentView() {
        return getChildCount() == 0 ? null : getChildAt(displayedChild);
    }

    public void showNext() {
        setDisplayedChild(displayedChild + 1);
    }

    public void showPrevious() {
        setDisplayedChild(displayedChild - 1);
    }

    public Animation getInAnimation() {
        return inAnimation;
    }

    public void setInAnimation(Animation value) {
        inAnimation = value;
    }

    public Animation getOutAnimation() {
        return outAnimation;
    }

    public void setOutAnimation(Animation value) {
        outAnimation = value;
    }

    @Override
    public void addView(View child, int index, ViewGroup.LayoutParams params) {
        super.addView(child, index, params);
        child.setVisibility(getChildCount() == 1 || index == displayedChild
                ? View.VISIBLE : View.GONE);
    }
}
