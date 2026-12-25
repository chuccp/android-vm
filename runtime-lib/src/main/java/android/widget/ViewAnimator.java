package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.View;
import android.view.animation.Animation;

/**
 * Guest 侧 android.widget.ViewAnimator（lib owner）。
 *
 * <p>AOSP 语义：只有 displayed child 可见，其余子项 GONE；measure/layout 只
 * 测量并摆放当前子项（native 容器在有 GONE 兄弟时量不到可见子项）。
 * {@link ViewFlipper} 等子类继承这里的展示与切换语义。
 */
public class ViewAnimator extends FrameLayout {

    private int mDisplayedChild;
    private Animation mInAnimation;
    private Animation mOutAnimation;

    public ViewAnimator(Context context) {
        super(context);
    }

    public ViewAnimator(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public ViewAnimator(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public ViewAnimator(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    public void setDisplayedChild(int whichChild) {
        mDisplayedChild = whichChild;
        showOnly();
        requestTraversal();
    }

    public int getDisplayedChild() {
        return mDisplayedChild;
    }

    public void showNext() {
        if (getChildCount() > 0) mDisplayedChild = (mDisplayedChild + 1) % getChildCount();
        showOnly();
        requestTraversal();
    }

    public void showPrevious() {
        int count = getChildCount();
        if (count > 0) mDisplayedChild = (mDisplayedChild - 1 + count) % count;
        showOnly();
        requestTraversal();
    }

    public View getCurrentView() {
        return displayedView();
    }

    public Animation getInAnimation() {
        return mInAnimation;
    }

    public void setInAnimation(Animation animation) {
        mInAnimation = animation;
    }

    public Animation getOutAnimation() {
        return mOutAnimation;
    }

    public void setOutAnimation(Animation animation) {
        mOutAnimation = animation;
    }

    public void setInAnimation(Context context, int resourceID) {
        if (context == null) return;
        setInAnimation(android.view.animation.AnimationUtils.loadAnimation(context, resourceID));
    }

    public void setOutAnimation(Context context, int resourceID) {
        if (context == null) return;
        setOutAnimation(android.view.animation.AnimationUtils.loadAnimation(context, resourceID));
    }

    public boolean getAnimateFirstView() {
        return false;
    }

    public void setAnimateFirstView(boolean animate) {
    }

    public int getBaseline() {
        return 0;
    }

    public CharSequence getAccessibilityClassName() {
        return null;
    }

    /** AOSP ViewAnimator.showOnly：只有 displayed child 可见，其余 GONE。 */
    private void showOnly() {
        final int count = getChildCount();
        if (count == 0) return;
        int index = mDisplayedChild;
        if (index < 0 || index >= count) index = 0;
        for (int i = 0; i < count; i++) {
            View child = getChildAt(i);
            if (child == null) continue;
            final int visibility = i == index ? VISIBLE : GONE;
            if (child.getVisibility() != visibility) child.setVisibility(visibility);
        }
    }

    private View displayedView() {
        final int count = getChildCount();
        if (count == 0) return null;
        int index = mDisplayedChild;
        if (index < 0 || index >= count) index = 0;
        return getChildAt(index);
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        showOnly();
        final int widthMode = MeasureSpec.getMode(widthMeasureSpec);
        final int heightMode = MeasureSpec.getMode(heightMeasureSpec);
        final int widthSize = widthMode == MeasureSpec.UNSPECIFIED
                ? 0 : MeasureSpec.getSize(widthMeasureSpec);
        final int heightSize = heightMode == MeasureSpec.UNSPECIFIED
                ? 0 : MeasureSpec.getSize(heightMeasureSpec);

        View child = displayedView();
        int childWidth = 0;
        int childHeight = 0;
        if (child != null) {
            child.measure(
                    MeasureSpec.makeMeasureSpec(widthSize, widthMode == MeasureSpec.EXACTLY
                            ? MeasureSpec.EXACTLY : MeasureSpec.AT_MOST),
                    MeasureSpec.makeMeasureSpec(heightSize, heightMode == MeasureSpec.EXACTLY
                            ? MeasureSpec.EXACTLY : MeasureSpec.AT_MOST));
            childWidth = child.getMeasuredWidth();
            childHeight = child.getMeasuredHeight();
        }

        final int padH = getPaddingLeft() + getPaddingRight();
        final int padV = getPaddingTop() + getPaddingBottom();
        setMeasuredDimension(
                widthMode == MeasureSpec.EXACTLY ? widthSize : childWidth + padH,
                heightMode == MeasureSpec.EXACTLY ? heightSize : childHeight + padV);
    }

    @Override
    protected void onLayout(boolean changed, int left, int top, int right, int bottom) {
        View child = displayedView();
        if (child == null) return;
        final int childLeft = getPaddingLeft();
        final int childTop = getPaddingTop();
        child.layout(childLeft, childTop,
                childLeft + child.getMeasuredWidth(),
                childTop + child.getMeasuredHeight());
    }

    /**
     * 触达宿主 traversal。
     *
     * <p>guest 的 {@code View.requestLayout()} 只置自身标志，不会通知 C++ 的
     * traversal 调度（{@code layout_requested}）；子项可见性变化后必须经
     * VmContext 缝显式请求一次，否则新露出的子项不会被重新测量/布局。
     */
    private void requestTraversal() {
        android.content.VmContext.requestLayout(this);
    }
}