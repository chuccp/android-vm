package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.View;
import android.view.animation.Animation;

/** Adapter-backed view animator with deterministic displayed-child semantics. */
public abstract class AdapterViewAnimator extends AdapterView<Adapter> {
    private int displayedChild;
    private boolean loopViews = true;
    private boolean animateFirstView = true;
    private Animation inAnimation;
    private Animation outAnimation;

    public AdapterViewAnimator(Context context) {
        super(context);
    }

    public AdapterViewAnimator(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public AdapterViewAnimator(Context context, AttributeSet attrs, int defStyleAttr) {
        this(context, attrs);
    }

    public AdapterViewAnimator(Context context, AttributeSet attrs, int defStyleAttr,
                               int defStyleRes) {
        this(context, attrs);
    }

    @Override
    public void setAdapter(Adapter adapter) {
        super.setAdapter(adapter);
        rebuildChildren();
    }

    protected void rebuildChildren() {
        removeAllViews();
        Adapter adapter = getAdapter();
        if (adapter == null) {
            displayedChild = 0;
            requestLayout();
            return;
        }
        int count = adapter.getCount();
        for (int i = 0; i < count; i++) {
            View child = adapter.getView(i, null, this);
            if (child != null) addView(child);
        }
        if (displayedChild >= count) displayedChild = Math.max(0, count - 1);
        applyDisplayedChild();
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
        if (loopViews) {
            displayedChild = ((whichChild % count) + count) % count;
        } else {
            displayedChild = Math.max(0, Math.min(whichChild, count - 1));
        }
        mSelectedPosition = displayedChild;
        mSelectedRowId = getAdapter() != null
                ? getAdapter().getItemId(displayedChild) : displayedChild;
        applyDisplayedChild();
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

    public void showNext(int steps) {
        setDisplayedChild(displayedChild + steps);
    }

    public void showPrevious(int steps) {
        setDisplayedChild(displayedChild - steps);
    }

    public void setLoopViews(boolean loopViews) {
        this.loopViews = loopViews;
    }

    public boolean getLoopViews() {
        return loopViews;
    }

    public void setAnimateFirstView(boolean animate) {
        animateFirstView = animate;
    }

    public boolean getAnimateFirstView() {
        return animateFirstView;
    }

    public Animation getInAnimation() {
        return inAnimation;
    }

    public void setInAnimation(Animation animation) {
        inAnimation = animation;
    }

    public void setInAnimation(Context context, int resourceId) {
        inAnimation = android.view.animation.AnimationUtils.loadAnimation(
                context, resourceId);
    }

    public Animation getOutAnimation() {
        return outAnimation;
    }

    public void setOutAnimation(Animation animation) {
        outAnimation = animation;
    }

    public void setOutAnimation(Context context, int resourceId) {
        outAnimation = android.view.animation.AnimationUtils.loadAnimation(
                context, resourceId);
    }

    public void fyiWillBeAdvancedByHostKThx() {
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int width = 0;
        int height = 0;
        for (int i = 0; i < getChildCount(); i++) {
            View child = getChildAt(i);
            child.measure(getChildMeasureSpec(widthMeasureSpec,
                            getPaddingLeft() + getPaddingRight(), child.getLayoutParams().width),
                    getChildMeasureSpec(heightMeasureSpec,
                            getPaddingTop() + getPaddingBottom(),
                            child.getLayoutParams().height));
            width = Math.max(width, child.getMeasuredWidth());
            height = Math.max(height, child.getMeasuredHeight());
        }
        setMeasuredDimension(resolveSize(width + getPaddingLeft() + getPaddingRight(),
                        widthMeasureSpec),
                resolveSize(height + getPaddingTop() + getPaddingBottom(),
                        heightMeasureSpec));
    }

    @Override
    protected void onLayout(boolean changed, int left, int top, int right, int bottom) {
        int childLeft = getPaddingLeft();
        int childTop = getPaddingTop();
        int childRight = right - left - getPaddingRight();
        int childBottom = bottom - top - getPaddingBottom();
        for (int i = 0; i < getChildCount(); i++) {
            getChildAt(i).layout(childLeft, childTop, childRight, childBottom);
        }
    }

    private void applyDisplayedChild() {
        for (int i = 0; i < getChildCount(); i++) {
            getChildAt(i).setVisibility(
                    i == displayedChild ? View.VISIBLE : View.GONE);
        }
        requestLayout();
    }
}
