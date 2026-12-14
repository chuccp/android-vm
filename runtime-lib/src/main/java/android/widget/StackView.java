package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.View;
import android.view.ViewGroup;

import java.util.ArrayList;
import java.util.List;
/**
 * Guest 侧 android.widget.StackView（lib owner）。
 *
 * <p>只为让真实布局 inflate 出与直装一致的视图树：测量/布局复用
 * {@link FrameLayout} 的既有语义，绘制仍由宿主按场景节点完成。
 *
 * <p>此前 setAdapter 生成的子视图全部同点叠放并 bringToFront，界面上三个
 * Stack 项互相压成一团（"Stack B" 与 "Stack A/C" 叠字）。这里按 AOSP
 * StackView 的口径复刻几何：
 * <ul>
 *   <li>每个适配器视图包一层 StackFrame（FrameLayout，内距 ceil(density * 4)）；</li>
 *   <li>measureChildren：子项按 round(宽 * 0.9) / round(高 * 0.9) 的 AT_MOST
 *       规格测量，perspective 位移取「容器尺寸 - 最大子项尺寸」；</li>
 *   <li>transformViewAtIndex（ITEMS_SLIDE_DOWN、NUM_ACTIVE_VIEWS=5）：第 p 层
 *       （p=0 为当前项）位移 x = p/3 * shiftX、y = (1 - p/3) * shiftY，
 *       当前项在最上层。</li>
 * </ul>
 * 直装实测（828×192 容器、3 项）：子项 283×168，位移 (0,24) / (182,16) /
 * (363,8) —— 与上述公式逐像素一致。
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

    /** AOSP StackView 的透视因子：子项按容器的 (1 - 0.1) 倍上限测量。 */
    private static final float PERSPECTIVE_SHIFT_FACTOR = 0.1f;
    /** AOSP StackView.NUM_ACTIVE_VIEWS。 */
    private static final int NUM_ACTIVE_VIEWS = 5;
    /** AOSP StackView.FRAME_PADDING（dp）。 */
    private static final int FRAME_PADDING_DP = 4;

    private Adapter mAdapter;
    private int mDisplayedChild;
    private final List<FrameLayout> mFrames = new ArrayList<>();

    private int mPerspectiveShiftX;
    private int mPerspectiveShiftY;

    /** AOSP 同形：数据适配器（描述符是 Adapter，不接受 Object 形参）。 */
    public <T extends Adapter> void setAdapter(T adapter) {
        mAdapter = adapter;
        rebuildItemViews();
    }

    public Adapter getAdapter() {
        return mAdapter;
    }

    /** 适配器就位后逐条生成子视图，每项包一层带内距的 StackFrame。 */
    private void rebuildItemViews() {
        removeAllViews();
        mFrames.clear();
        if (mAdapter == null) return;
        final int framePadding = framePaddingPx();
        final int count = mAdapter.getCount();
        for (int i = 0; i < count; i++) {
            View item = mAdapter.getView(i, null, this);
            if (item == null) continue;
            FrameLayout frame = new FrameLayout(getContext());
            frame.setPadding(framePadding, framePadding, framePadding, framePadding);
            frame.addView(item);
            mFrames.add(frame);
            addView(frame);
        }
        applyStackOrder();
        requestLayout();
        invalidate();
        android.content.VmContext.requestLayout(this);
    }

    private int framePaddingPx() {
        float density = 3.0f;
        if (getContext() != null && getContext().getResources() != null) {
            density = getContext().getResources().getDisplayMetrics().density;
        }
        if (density <= 0f) density = 1f;
        return (int) Math.ceil(density * FRAME_PADDING_DP);
    }

    /** 当前项在最上层：按"层号从远到近"依次 bringToFront。 */
    private void applyStackOrder() {
        final int count = mFrames.size();
        if (count == 0) return;
        for (int depth = count - 1; depth >= 0; depth--) {
            FrameLayout frame = mFrames.get(depth);
            if (frame != null && frame.getParent() == this) bringChildToFront(frame);
        }
    }

    /** 第 index 项的层号：0 = 当前项，1 = 下一项……（AOSP 的相对索引）。 */
    private int stackDepth(int index) {
        final int count = mFrames.size();
        if (count == 0) return 0;
        int depth = index - mDisplayedChild;
        if (depth < 0) depth += count;
        return depth;
    }

    public void showNext() {
        if (mFrames.isEmpty()) return;
        mDisplayedChild = (mDisplayedChild + 1) % mFrames.size();
        applyStackOrder();
        requestLayout();
        invalidate();
        android.content.VmContext.requestLayout(this);
    }

    public void showPrevious() {
        if (mFrames.isEmpty()) return;
        mDisplayedChild = (mDisplayedChild + mFrames.size() - 1) % mFrames.size();
        applyStackOrder();
        requestLayout();
        invalidate();
        android.content.VmContext.requestLayout(this);
    }

    public void setDisplayedChild(int whichChild) {
        mDisplayedChild = whichChild;
        applyStackOrder();
        requestLayout();
        invalidate();
        android.content.VmContext.requestLayout(this);
    }

    public int getDisplayedChild() {
        return mDisplayedChild;
    }

    public void setInAnimation(android.view.animation.Animation animation) {
    }

    public void setOutAnimation(android.view.animation.Animation animation) {
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int widthSize = MeasureSpec.getSize(widthMeasureSpec);
        int heightSize = MeasureSpec.getSize(heightMeasureSpec);
        if (MeasureSpec.getMode(widthMeasureSpec) == MeasureSpec.UNSPECIFIED) widthSize = 0;
        if (MeasureSpec.getMode(heightMeasureSpec) == MeasureSpec.UNSPECIFIED) heightSize = 0;
        setMeasuredDimension(widthSize, heightSize);

        // AOSP StackView.measureChildren：子项上限按容器的 (1 - 透视因子) 取。
        final int childWidth = Math.round(widthSize * (1 - PERSPECTIVE_SHIFT_FACTOR))
                - getPaddingLeft() - getPaddingRight();
        final int childHeight = Math.round(heightSize * (1 - PERSPECTIVE_SHIFT_FACTOR))
                - getPaddingTop() - getPaddingBottom();
        int maxWidth = 0;
        int maxHeight = 0;
        for (int i = 0; i < mFrames.size(); i++) {
            FrameLayout frame = mFrames.get(i);
            if (frame == null) continue;
            frame.measure(MeasureSpec.makeMeasureSpec(Math.max(0, childWidth),
                            MeasureSpec.AT_MOST),
                    MeasureSpec.makeMeasureSpec(Math.max(0, childHeight),
                            MeasureSpec.AT_MOST));
            maxWidth = Math.max(maxWidth, frame.getMeasuredWidth());
            maxHeight = Math.max(maxHeight, frame.getMeasuredHeight());
        }

        mPerspectiveShiftX = Math.round(PERSPECTIVE_SHIFT_FACTOR * widthSize);
        mPerspectiveShiftY = Math.round(PERSPECTIVE_SHIFT_FACTOR * heightSize);
        // AOSP：有富余空间时把子项摊开（位移 = 容器尺寸 - 最大子项尺寸）。
        if (maxWidth > 0 && !mFrames.isEmpty() && maxWidth < childWidth) {
            mPerspectiveShiftX = widthSize - maxWidth;
        }
        if (maxHeight > 0 && !mFrames.isEmpty() && maxHeight < childHeight) {
            mPerspectiveShiftY = heightSize - maxHeight;
        }
    }

    @Override
    protected void onLayout(boolean changed, int left, int top, int right, int bottom) {
        final int padLeft = getPaddingLeft();
        final int padTop = getPaddingTop();
        final int steps = Math.max(1, NUM_ACTIVE_VIEWS - 2);
        for (int i = 0; i < mFrames.size(); i++) {
            FrameLayout frame = mFrames.get(i);
            if (frame == null) continue;
            // AOSP transformViewAtIndex：index = NUM_ACTIVE_VIEWS - 相对索引 - 1，
            // r = index / (NUM_ACTIVE_VIEWS - 2)，位移 x = (1 - r) * shiftX、
            // y = r * shiftY（ITEMS_SLIDE_DOWN）。
            int depth = stackDepth(i);
            if (depth > steps) depth = steps;
            final float ratio = 1f - (float) depth / steps;
            final int offsetX = Math.round((1f - ratio) * mPerspectiveShiftX);
            final int offsetY = Math.round(ratio * mPerspectiveShiftY);
            final int childLeft = padLeft + offsetX;
            final int childTop = padTop + offsetY;
            frame.layout(childLeft, childTop,
                    childLeft + frame.getMeasuredWidth(),
                    childTop + frame.getMeasuredHeight());
        }
    }
}
