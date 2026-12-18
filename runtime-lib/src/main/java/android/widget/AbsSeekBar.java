package android.widget;

/**
 * Guest 侧 android.widget.AbsSeekBar（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class AbsSeekBar extends android.widget.ProgressBar {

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
    }

    public android.graphics.drawable.Drawable getThumb() {
        return null;
    }

    public void setThumbTintList(android.content.res.ColorStateList a0) {
    }

    public android.content.res.ColorStateList getThumbTintList() {
        return null;
    }

    public void setThumbTintMode(android.graphics.PorterDuff.Mode a0) {
    }

    public void setThumbTintBlendMode(android.graphics.BlendMode a0) {
    }

    public android.graphics.PorterDuff.Mode getThumbTintMode() {
        return null;
    }

    public android.graphics.BlendMode getThumbTintBlendMode() {
        return null;
    }

    public int getThumbOffset() {
        return 0;
    }

    public void setThumbOffset(int a0) {
    }

    public void setSplitTrack(boolean a0) {
    }

    public boolean getSplitTrack() {
        return false;
    }

    public void setTickMark(android.graphics.drawable.Drawable a0) {
    }

    public android.graphics.drawable.Drawable getTickMark() {
        return null;
    }

    public void setTickMarkTintList(android.content.res.ColorStateList a0) {
    }

    public android.content.res.ColorStateList getTickMarkTintList() {
        return null;
    }

    public void setTickMarkTintMode(android.graphics.PorterDuff.Mode a0) {
    }

    public void setTickMarkTintBlendMode(android.graphics.BlendMode a0) {
    }

    public android.graphics.PorterDuff.Mode getTickMarkTintMode() {
        return null;
    }

    public android.graphics.BlendMode getTickMarkTintBlendMode() {
        return null;
    }

    public void setKeyProgressIncrement(int a0) {
    }

    public int getKeyProgressIncrement() {
        return 0;
    }

    public void setMin(int a0) {
    }

    public void setMax(int a0) {
    }

    public boolean verifyDrawable(android.graphics.drawable.Drawable a0) {
        return false;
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
