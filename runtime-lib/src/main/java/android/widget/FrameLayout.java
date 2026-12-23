package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.ViewGroup;

/**
 * Guest 侧 android.widget.FrameLayout（lib owner）。
 *
 * <p>按 AOSP 公开面提供容器语义：四个构造器形态、{@link LayoutParams}（子项
 * 左上重叠所需的 gravity/边距面）、LayoutParams 工厂与 checkLayoutParams。
 *
 * <p>measure/layout 是本类唯一的 native 面：由渲染管线按描述符绑定
 * （ContainerOnMeasure/ContainerOnLayout，AOSP FrameLayout 行为：MATCH_PARENT
 * 第二轮测量、子项左上重叠摆放）。与 Canvas.java 同型——类归 lib，能力绑定在
 * C++ 实现，二者按方法签名一一对应。
 */
public class FrameLayout extends ViewGroup {

    /** AOSP 同形：未指定 gravity。 */
    public static final int UNSPECIFIED_GRAVITY = -1;

    /** AOSP 同形：FrameLayout 子项布局参数（边距 + gravity）。 */
    public static class LayoutParams extends ViewGroup.MarginLayoutParams {

        /** AOSP 同形：本 LP 的 gravity；UNSPECIFIED_GRAVITY = 未指定。 */
        public int gravity = UNSPECIFIED_GRAVITY;

        public LayoutParams(Context context, AttributeSet attrs) {
            super(context, attrs);
            if (context == null || attrs == null) return;
            android.content.res.TypedArray a = context.obtainStyledAttributes(
                    attrs, new int[] { android.R.attr.layout_gravity });
            if (a.hasValue(0)) gravity = a.getInt(0, UNSPECIFIED_GRAVITY);
            a.recycle();
        }

        public LayoutParams(int width, int height) {
            super(width, height);
        }

        public LayoutParams(int width, int height, int gravity) {
            super(width, height);
            this.gravity = gravity;
        }

        public LayoutParams(ViewGroup.LayoutParams source) {
            super(source);
        }

        public LayoutParams(ViewGroup.MarginLayoutParams source) {
            super(source);
        }

        public LayoutParams(LayoutParams source) {
            super(source);
            if (source != null) {
                this.gravity = source.gravity;
            }
        }
    }

    public FrameLayout(Context context) {
        super(context);
    }

    public FrameLayout(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public FrameLayout(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public FrameLayout(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    private int mGravity = UNSPECIFIED_GRAVITY;

    /** 子项对齐（自定义控件常按 LinearLayout 习惯调用 setGravity）。 */
    public void setGravity(int gravity) {
        mGravity = gravity;
    }

    public int getGravity() {
        return mGravity;
    }

    /** 渲染管线绑定：AOSP FrameLayout.onMeasure 语义。 */
    @Override
    protected native void onMeasure(int widthMeasureSpec, int heightMeasureSpec);

    /** 渲染管线绑定：AOSP FrameLayout.onLayout 语义（子项左上重叠 + gravity）。 */
    @Override
    protected native void onLayout(boolean changed, int left, int top, int right, int bottom);

    @Override
    protected ViewGroup.LayoutParams generateDefaultLayoutParams() {
        return new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT);
    }

    @Override
    protected ViewGroup.LayoutParams generateLayoutParams(ViewGroup.LayoutParams source) {
        if (source instanceof MarginLayoutParams) {
            return new LayoutParams((MarginLayoutParams) source);
        }
        return new LayoutParams(source);
    }

    @Override
    public ViewGroup.LayoutParams generateLayoutParams(AttributeSet attrs) {
        return new LayoutParams(getContext(), attrs);
    }

    @Override
    protected boolean checkLayoutParams(ViewGroup.LayoutParams params) {
        return params instanceof LayoutParams;
    }
}
