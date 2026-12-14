package android.widget;

import android.content.Context;
import android.util.AttributeSet;
/**
 * Guest 侧 android.widget.StackView（lib owner）。
 *
 * <p>只为让真实布局 inflate 出与直装一致的视图树：测量/布局复用
 * {@link FrameLayout} 的既有语义，绘制仍由宿主按场景节点完成。
 */
public class StackView extends FrameLayout {

    public StackView(Context context) {
        super(context);
    }

    public StackView(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public StackView(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public StackView(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    private Adapter mAdapter;
    private int mDisplayedChild;

    /** AOSP 同形：数据适配器（描述符是 Adapter，不接受 Object 形参）。 */
    public <T extends Adapter> void setAdapter(T adapter) {
        mAdapter = adapter;
        rebuildItemViews();
    }

    public Adapter getAdapter() {
        return mAdapter;
    }

    /**
     * 适配器就位后逐条生成子视图：StackView 是"叠放"的，全部子视图同点叠在
     * 一起，当前 displayed child 在最上层。此前只有空壳，64dp 区域恒空白。
     */
    private void rebuildItemViews() {
        removeAllViews();
        if (mAdapter == null) return;
        final int count = mAdapter.getCount();
        for (int i = 0; i < count; i++) {
            android.view.View child = mAdapter.getView(i, null, this);
            if (child != null) addView(child);
        }
        applyDisplayedChild();
        requestLayout();
        invalidate();
    }

    /** 叠放语义：displayed child 提到最前，其余仍在同一位置（被它盖住）。 */
    private void applyDisplayedChild() {
        if (mDisplayedChild < 0 || mDisplayedChild >= getChildCount()) return;
        getChildAt(mDisplayedChild).bringToFront();
    }

    public void showNext() {
        if (getChildCount() == 0) return;
        mDisplayedChild = (mDisplayedChild + 1) % getChildCount();
        applyDisplayedChild();
        invalidate();
    }

    public void showPrevious() {
        if (getChildCount() == 0) return;
        mDisplayedChild = (mDisplayedChild + getChildCount() - 1) % getChildCount();
        applyDisplayedChild();
        invalidate();
    }

    public void setDisplayedChild(int whichChild) {
        mDisplayedChild = whichChild;
        applyDisplayedChild();
        invalidate();
    }

    public int getDisplayedChild() {
        return mDisplayedChild;
    }

    public void setInAnimation(android.view.animation.Animation animation) {
    }

    public void setOutAnimation(android.view.animation.Animation animation) {
    }
}
