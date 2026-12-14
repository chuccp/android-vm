package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.View;
/**
 * Guest 侧 android.widget.ViewFlipper（lib owner）。
 *
 * <p>AOSP 的 ViewFlipper 继承 ViewAnimator，{@code showOnly} 会把非当前子项
 * 置为 GONE。此前这里只记 {@code mDisplayedChild}、从不改可见性，两个子项
 * 叠在同一位置一起画：组件实验室页 "ViewFlipper · 第 1 页" 与 "第 2 页"
 * 叠字（直装只显示当前页）。
 *
 * <p>measure/layout 不再走 {@link FrameLayout} 的 native 容器实现：有 GONE
 * 兄弟时它量不到可见子项（实测当前页 bounds 恒为 [0,0][0,0]，整行空白）。
 * 这里按 ViewAnimator 的实际语义自己量/排：只有当前子项参与，且铺满容器。
 */
public class ViewFlipper extends FrameLayout {

    public ViewFlipper(Context context) {
        super(context);
    }

    public ViewFlipper(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public ViewFlipper(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public ViewFlipper(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    private int mFlipInterval = 3000;
    private boolean mAutoStart;
    private boolean mFlipping;
    private int mDisplayedChild;

    public void setFlipInterval(int milliseconds) {
        mFlipInterval = milliseconds;
    }

    public int getFlipInterval() {
        return mFlipInterval;
    }

    public void setAutoStart(boolean autoStart) {
        mAutoStart = autoStart;
    }

    public boolean isAutoStart() {
        return mAutoStart;
    }

    public void startFlipping() {
        mFlipping = true;
    }

    public void stopFlipping() {
        mFlipping = false;
    }

    public boolean isFlipping() {
        return mFlipping;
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

    public void setDisplayedChild(int whichChild) {
        mDisplayedChild = whichChild;
        showOnly();
        requestTraversal();
    }

    public int getDisplayedChild() {
        return mDisplayedChild;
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

    public void setInAnimation(android.view.animation.Animation animation) {
    }

    public void setOutAnimation(android.view.animation.Animation animation) {
    }
}
