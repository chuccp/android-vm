package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.MotionEvent;
import android.view.View;
/**
 * Guest 侧 android.widget.ScrollView（lib owner）。
 *
 * <p>只为让真实布局 inflate 出与直装一致的视图树：测量/布局复用
 * {@link FrameLayout} 的既有语义，绘制仍由宿主按场景节点完成。
 */
public class ScrollView extends FrameLayout {

    public ScrollView(Context context) {
        super(context);
    }

    public ScrollView(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public ScrollView(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public ScrollView(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    private LegacyDragScroller mDrag;

    /**
     * AOSP ScrollView.mFillViewport：内容不足一屏时把唯一子项拉伸到视口高度，
     * 让子项里的 layout_weight / 底部对齐区域参与整屏分配。
     */
    private boolean mFillViewport;

    public void setFillViewport(boolean fillViewport) {
        if (mFillViewport != fillViewport) {
            mFillViewport = fillViewport;
            requestLayout();
        }
    }

    public boolean isFillViewport() {
        return mFillViewport;
    }

    private LegacyDragScroller drag() {
        if (mDrag == null) mDrag = new LegacyDragScroller(this, false);
        return mDrag;
    }

    @Override
    public boolean onInterceptTouchEvent(MotionEvent ev) {
        return drag().onInterceptTouchEvent(ev);
    }

    @Override
    public boolean onTouchEvent(MotionEvent ev) {
        return drag().onTouchEvent(ev);
    }

    @Override
    public void computeScroll() {
        if (mDrag != null) mDrag.computeScroll();
    }

    private int maxScrollY() {
        int contentHeight = 0;
        for (int i = 0; i < getChildCount(); i++) {
            View child = getChildAt(i);
            if (child == null || child.getVisibility() == GONE) continue;
            contentHeight = Math.max(contentHeight, child.getBottom() + getPaddingBottom());
        }
        return Math.max(0, contentHeight - getHeight());
    }

    @Override
    public void scrollTo(int x, int y) {
        if (y < 0) y = 0;
        int max = maxScrollY();
        if (y > max) y = max;
        super.scrollTo(x, y);
    }

    @Override
    public boolean canScrollVertically(int direction) {
        if (direction < 0) return getScrollY() > 0;
        if (direction > 0) return getScrollY() < maxScrollY();
        return false;
    }

    public void smoothScrollTo(int x, int y) {
        scrollTo(x, y);
    }

    public void smoothScrollBy(int dx, int dy) {
        scrollBy(dx, dy);
    }
}
