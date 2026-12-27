package android.graphics.drawable;

import android.graphics.Rect;

/**
 * AOSP InsetDrawable：把子 Drawable 按四边内缩量布局并绘制。
 * 背景/前景里常见的阴影留白包装（如 GlassCardBgDrawable）都依赖这一语义。
 */
public class InsetDrawable extends android.graphics.drawable.DrawableWrapper {

    private int mInsetLeft;
    private int mInsetTop;
    private int mInsetRight;
    private int mInsetBottom;

    public InsetDrawable(android.graphics.drawable.Drawable a0, int inset) {
        this(a0, inset, inset, inset, inset);
    }

    public InsetDrawable(android.graphics.drawable.Drawable a0, float inset) {
        this(a0, (int) inset, (int) inset, (int) inset, (int) inset);
    }

    public InsetDrawable(android.graphics.drawable.Drawable a0, int left, int top, int right, int bottom) {
        super(a0);
        mInsetLeft = left;
        mInsetTop = top;
        mInsetRight = right;
        mInsetBottom = bottom;
        if (a0 != null) a0.setBounds(insetBounds(getBounds()));
    }

    public InsetDrawable(android.graphics.drawable.Drawable a0, float left, float top, float right, float bottom) {
        this(a0, (int) left, (int) top, (int) right, (int) bottom);
    }

    private Rect insetBounds(Rect bounds) {
        if (bounds == null) return new Rect(0, 0, 0, 0);
        int left = bounds.left + mInsetLeft;
        int top = bounds.top + mInsetTop;
        int right = Math.max(left, bounds.right - mInsetRight);
        int bottom = Math.max(top, bounds.bottom - mInsetBottom);
        return new Rect(left, top, right, bottom);
    }

    @Override
    protected void onBoundsChange(Rect bounds) {
        android.graphics.drawable.Drawable child = getDrawable();
        if (child != null) child.setBounds(insetBounds(bounds));
    }

    @Override
    public void draw(android.graphics.Canvas canvas) {
        android.graphics.drawable.Drawable child = getDrawable();
        if (child == null) return;
        // 每次绘制按当前 bounds 重新布局子 Drawable，避免仅依赖
        // View.setBackground 是否触发 onBoundsChange 的时序差异。
        child.setBounds(insetBounds(getBounds()));
        child.draw(canvas);
    }

    public void inflate(android.content.res.Resources a0, org.xmlpull.v1.XmlPullParser a1, android.util.AttributeSet a2, android.content.res.Resources.Theme a3) {
    }

    public void applyTheme(android.content.res.Resources.Theme a0) {
    }

    @Override
    public boolean getPadding(Rect padding) {
        if (padding == null) return false;
        boolean childPadding = super.getPadding(padding);
        padding.left += mInsetLeft;
        padding.top += mInsetTop;
        padding.right += mInsetRight;
        padding.bottom += mInsetBottom;
        return childPadding || mInsetLeft != 0 || mInsetTop != 0 || mInsetRight != 0 || mInsetBottom != 0;
    }

    @Override
    public int getIntrinsicWidth() {
        int child = super.getIntrinsicWidth();
        return child < 0 ? -1 : child + mInsetLeft + mInsetRight;
    }

    @Override
    public int getIntrinsicHeight() {
        int child = super.getIntrinsicHeight();
        return child < 0 ? -1 : child + mInsetTop + mInsetBottom;
    }

    @Override
    public int getOpacity() {
        return super.getOpacity();
    }
}
