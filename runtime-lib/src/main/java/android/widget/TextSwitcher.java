package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.View;
/**
 * Guest 侧 android.widget.TextSwitcher（lib owner）。
 *
 * <p>与 {@link ViewFlipper} 同源：ViewAnimator 的 showOnly 语义此前缺失，
 * "TextSwitcher · 视图 1/2" 两个子项叠在同一位置一起画（直装只显示当前视图）。
 * measure/layout 同样自己实现（native 容器在有 GONE 兄弟时量不到可见子项）。
 */
public class TextSwitcher extends FrameLayout {

    public TextSwitcher(Context context) {
        super(context);
    }

    public TextSwitcher(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public TextSwitcher(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public TextSwitcher(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    private boolean mAnimateFirstView = true;
    private CharSequence mCurrentText = "";

    /** AOSP 同形：首次切换是否走动画。 */
    public void setAnimateFirstView(boolean animate) {
        mAnimateFirstView = animate;
    }

    public boolean getAnimateFirstView() {
        return mAnimateFirstView;
    }

    /** AOSP 同形：当前展示文本（切换动画由渲染面承接）。 */
    public void setCurrentText(CharSequence text) {
        mCurrentText = text == null ? "" : text;
    }

    public CharSequence getCurrentText() {
        return mCurrentText;
    }

    public void setText(CharSequence text) {
        setCurrentText(text);
    }

    private ViewSwitcher.ViewFactory mFactory;

    /** AOSP ViewSwitcher：保存工厂并预先创建两个子视图。 */
    public void setFactory(ViewSwitcher.ViewFactory factory) {
        mFactory = factory;
    }

    public ViewSwitcher.ViewFactory getFactory() {
        return mFactory;
    }

    public void setInAnimation(android.view.animation.Animation animation) {
    }

    public void setOutAnimation(android.view.animation.Animation animation) {
    }

    // ---- ViewAnimator 族（AOSP 里由 ViewAnimator/FrameLayout 提供）----

    private int mDisplayedChild;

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
     * 触达宿主 traversal：guest 的 {@code View.requestLayout()} 不会通知 C++ 的
     * traversal 调度，子项可见性变化后必须显式请求一次。
     */
    private void requestTraversal() {
        android.content.VmContext.requestLayout(this);
    }
}
