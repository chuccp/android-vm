package android.graphics.drawable;

/**
 * Guest 侧 android.graphics.drawable.LayerDrawable（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class LayerDrawable extends android.graphics.drawable.Drawable implements android.graphics.drawable.Drawable.Callback {

    public static final int INSET_UNDEFINED = -2147483648;
    public static final int PADDING_MODE_NEST = 0;
    public static final int PADDING_MODE_STACK = 1;

    private Drawable[] mDrawables;

    public LayerDrawable(android.graphics.drawable.Drawable[] a0) {
        mDrawables = a0 == null ? new Drawable[0] : a0.clone();
        for (Drawable d : mDrawables) {
            if (d != null) d.setCallback(this);
        }
    }

    public void inflate(android.content.res.Resources a0, org.xmlpull.v1.XmlPullParser a1, android.util.AttributeSet a2, android.content.res.Resources.Theme a3) {
    }

    public void applyTheme(android.content.res.Resources.Theme a0) {
    }

    public boolean canApplyTheme() {
        return false;
    }

    public boolean isProjected() {
        return false;
    }

    public int addLayer(android.graphics.drawable.Drawable a0) {
        Drawable[] next = new Drawable[mDrawables.length + 1];
        System.arraycopy(mDrawables, 0, next, 0, mDrawables.length);
        next[mDrawables.length] = a0;
        if (a0 != null) a0.setCallback(this);
        mDrawables = next;
        return next.length - 1;
    }

    public android.graphics.drawable.Drawable findDrawableByLayerId(int a0) {
        return null;
    }

    public void setId(int a0, int a1) {
    }

    public int getId(int a0) {
        return 0;
    }

    public int getNumberOfLayers() {
        return mDrawables == null ? 0 : mDrawables.length;
    }

    public boolean setDrawableByLayerId(int a0, android.graphics.drawable.Drawable a1) {
        return false;
    }

    public int findIndexByLayerId(int a0) {
        return 0;
    }

    public void setDrawable(int a0, android.graphics.drawable.Drawable a1) {
        if (mDrawables == null || a0 < 0 || a0 >= mDrawables.length) return;
        mDrawables[a0] = a1;
        if (a1 != null) a1.setCallback(this);
    }

    public android.graphics.drawable.Drawable getDrawable(int a0) {
        if (mDrawables == null || a0 < 0 || a0 >= mDrawables.length) return null;
        return mDrawables[a0];
    }

    public void setLayerSize(int a0, int a1, int a2) {
    }

    public void setLayerWidth(int a0, int a1) {
    }

    public int getLayerWidth(int a0) {
        return 0;
    }

    public void setLayerHeight(int a0, int a1) {
    }

    public int getLayerHeight(int a0) {
        return 0;
    }

    public void setLayerGravity(int a0, int a1) {
    }

    public int getLayerGravity(int a0) {
        return 0;
    }

    public void setLayerInset(int a0, int a1, int a2, int a3, int a4) {
    }

    public void setLayerInsetRelative(int a0, int a1, int a2, int a3, int a4) {
    }

    public void setLayerInsetLeft(int a0, int a1) {
    }

    public int getLayerInsetLeft(int a0) {
        return 0;
    }

    public void setLayerInsetRight(int a0, int a1) {
    }

    public int getLayerInsetRight(int a0) {
        return 0;
    }

    public void setLayerInsetTop(int a0, int a1) {
    }

    public int getLayerInsetTop(int a0) {
        return 0;
    }

    public void setLayerInsetBottom(int a0, int a1) {
    }

    public int getLayerInsetBottom(int a0) {
        return 0;
    }

    public void setLayerInsetStart(int a0, int a1) {
    }

    public int getLayerInsetStart(int a0) {
        return 0;
    }

    public void setLayerInsetEnd(int a0, int a1) {
    }

    public int getLayerInsetEnd(int a0) {
        return 0;
    }

    public void setPaddingMode(int a0) {
    }

    public int getPaddingMode() {
        return 0;
    }

    public void invalidateDrawable(android.graphics.drawable.Drawable a0) {
    }

    public void scheduleDrawable(android.graphics.drawable.Drawable a0, java.lang.Runnable a1, long a2) {
    }

    public void unscheduleDrawable(android.graphics.drawable.Drawable a0, java.lang.Runnable a1) {
    }

    public void draw(android.graphics.Canvas a0) {
        if (mDrawables == null) return;
        for (Drawable d : mDrawables) {
            if (d != null) d.draw(a0);
        }
    }

    public int getChangingConfigurations() {
        return 0;
    }

    public boolean getPadding(android.graphics.Rect a0) {
        return false;
    }

    public void setPadding(int a0, int a1, int a2, int a3) {
    }

    public void setPaddingRelative(int a0, int a1, int a2, int a3) {
    }

    public int getLeftPadding() {
        return 0;
    }

    public int getRightPadding() {
        return 0;
    }

    public int getStartPadding() {
        return 0;
    }

    public int getEndPadding() {
        return 0;
    }

    public int getTopPadding() {
        return 0;
    }

    public int getBottomPadding() {
        return 0;
    }

    public void getOutline(android.graphics.Outline a0) {
    }

    public void setHotspot(float a0, float a1) {
    }

    public void setHotspotBounds(int a0, int a1, int a2, int a3) {
    }

    public void getHotspotBounds(android.graphics.Rect a0) {
    }

    public boolean setVisible(boolean a0, boolean a1) {
        boolean changed = false;
        if (mDrawables != null) {
            for (Drawable d : mDrawables) {
                if (d != null) changed |= d.setVisible(a0, a1);
            }
        }
        return changed;
    }

    public void setDither(boolean a0) {
    }

    public void setAlpha(int a0) {
    }

    public int getAlpha() {
        return 0;
    }

    public void setColorFilter(android.graphics.ColorFilter a0) {
    }

    public void setTintList(android.content.res.ColorStateList a0) {
    }

    public void setTintBlendMode(android.graphics.BlendMode a0) {
    }

    public void setOpacity(int a0) {
    }

    public int getOpacity() {
        return 0;
    }

    public void setAutoMirrored(boolean a0) {
    }

    public boolean isAutoMirrored() {
        return false;
    }

    public void jumpToCurrentState() {
    }

    public boolean isStateful() {
        return false;
    }

    public boolean hasFocusStateSpecified() {
        return false;
    }

    public boolean onStateChange(int[] a0) {
        return false;
    }

    public boolean onLevelChange(int a0) {
        return false;
    }

    public void onBoundsChange(android.graphics.Rect a0) {
    }

    public int getIntrinsicWidth() {
        return 0;
    }

    public int getIntrinsicHeight() {
        return 0;
    }

    public android.graphics.drawable.Drawable.ConstantState getConstantState() {
        return null;
    }

    public android.graphics.drawable.Drawable mutate() {
        return null;
    }

    public boolean onLayoutDirectionChanged(int a0) {
        return false;
    }
}
