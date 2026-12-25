package android.widget;

/**
 * Guest 侧 android.widget.AbsSeekBar（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class AbsSeekBar extends android.widget.ProgressBar {

    private android.graphics.drawable.Drawable mThumb;
    private int mThumbOffset;
    private boolean mSplitTrack;
    private android.graphics.drawable.Drawable mTickMark;
    private int mKeyProgressIncrement = 1;
    private android.content.res.ColorStateList mThumbTintList;
    private android.content.res.ColorStateList mTickMarkTintList;
    private android.graphics.PorterDuff.Mode mThumbTintMode;
    private android.graphics.PorterDuff.Mode mTickMarkTintMode;
    private android.graphics.BlendMode mThumbTintBlendMode;
    private android.graphics.BlendMode mTickMarkTintBlendMode;

    public AbsSeekBar(android.content.Context a0) {
        super(a0);
    }

    public AbsSeekBar(android.content.Context a0, android.util.AttributeSet a1) {
        super(a0);
    }

    public AbsSeekBar(android.content.Context a0, android.util.AttributeSet a1, int a2) {
        super(a0);
    }

    public AbsSeekBar(android.content.Context a0, android.util.AttributeSet a1, int a2, int a3) {
        super(a0);
    }

    public void setThumb(android.graphics.drawable.Drawable a0) {
        if (mThumb == a0) return;
        mThumb = a0;
        if (a0 != null) {
            a0.setCallback(this);
        }
        invalidate();
    }

    public android.graphics.drawable.Drawable getThumb() {
        if (mThumb == null) {
            float density = 1f;
            if (getContext() != null && getContext().getResources() != null
                    && getContext().getResources().getDisplayMetrics() != null) {
                density = getContext().getResources().getDisplayMetrics().density;
            }
            if (density <= 0f) density = 1f;
            android.graphics.drawable.GradientDrawable thumb =
                    new android.graphics.drawable.GradientDrawable();
            thumb.setShape(android.graphics.drawable.GradientDrawable.OVAL);
            thumb.setColor(0xFFE0E0E0);
            int size = Math.max(1, Math.round(12f * density));
            thumb.setSize(size, size);
            thumb.setCallback(this);
            mThumb = thumb;
        }
        return mThumb;
    }

    public void setThumbTintList(android.content.res.ColorStateList a0) {
        mThumbTintList = a0;
    }

    public android.content.res.ColorStateList getThumbTintList() {
        return mThumbTintList;
    }

    public void setThumbTintMode(android.graphics.PorterDuff.Mode a0) {
        mThumbTintMode = a0;
    }

    public void setThumbTintBlendMode(android.graphics.BlendMode a0) {
        mThumbTintBlendMode = a0;
    }

    public android.graphics.PorterDuff.Mode getThumbTintMode() {
        return mThumbTintMode;
    }

    public android.graphics.BlendMode getThumbTintBlendMode() {
        return mThumbTintBlendMode;
    }

    public int getThumbOffset() {
        return mThumbOffset;
    }

    public void setThumbOffset(int a0) {
        mThumbOffset = a0;
        invalidate();
    }

    public void setSplitTrack(boolean a0) {
        mSplitTrack = a0;
    }

    public boolean getSplitTrack() {
        return mSplitTrack;
    }

    public void setTickMark(android.graphics.drawable.Drawable a0) {
        mTickMark = a0;
        if (a0 != null) a0.setCallback(this);
        invalidate();
    }

    public android.graphics.drawable.Drawable getTickMark() {
        return mTickMark;
    }

    public void setTickMarkTintList(android.content.res.ColorStateList a0) {
        mTickMarkTintList = a0;
    }

    public android.content.res.ColorStateList getTickMarkTintList() {
        return mTickMarkTintList;
    }

    public void setTickMarkTintMode(android.graphics.PorterDuff.Mode a0) {
        mTickMarkTintMode = a0;
    }

    public void setTickMarkTintBlendMode(android.graphics.BlendMode a0) {
        mTickMarkTintBlendMode = a0;
    }

    public android.graphics.PorterDuff.Mode getTickMarkTintMode() {
        return mTickMarkTintMode;
    }

    public android.graphics.BlendMode getTickMarkTintBlendMode() {
        return mTickMarkTintBlendMode;
    }

    public void setKeyProgressIncrement(int a0) {
        mKeyProgressIncrement = a0;
    }

    public int getKeyProgressIncrement() {
        return mKeyProgressIncrement;
    }

    public void setMin(int a0) {
    }

    public void setMax(int a0) {
        super.setMax(a0);
        if (getProgress() > getMax()) setProgress(getMax());
    }

    public boolean verifyDrawable(android.graphics.drawable.Drawable a0) {
        return a0 != null && (a0 == mThumb || a0 == mTickMark
                || a0 == getProgressDrawable() || super.verifyDrawable(a0));
    }

    public void jumpDrawablesToCurrentState() {
    }

    public void drawableStateChanged() {
    }

    public void drawableHotspotChanged(float a0, float a1) {
    }

    public void onSizeChanged(int a0, int a1, int a2, int a3) {
    }

    public void setSystemGestureExclusionRects(java.util.List<android.graphics.Rect> a0) {
    }

    public void onDraw(android.graphics.Canvas a0) {
    }

    public void onMeasure(int a0, int a1) {
    }

    public boolean onTouchEvent(android.view.MotionEvent a0) {
        return false;
    }

    public boolean onKeyDown(int a0, android.view.KeyEvent a1) {
        return false;
    }

    public java.lang.CharSequence getAccessibilityClassName() {
        return null;
    }

    public void onRtlPropertiesChanged(int a0) {
    }
}
