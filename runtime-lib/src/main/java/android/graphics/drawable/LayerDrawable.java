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
    private int[] mIds;

    public LayerDrawable(android.graphics.drawable.Drawable[] a0) {
        mDrawables = a0 == null ? new Drawable[0] : a0.clone();
        mIds = new int[mDrawables.length];
        java.util.Arrays.fill(mIds, -1);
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
        int[] nextIds = new int[mDrawables.length + 1];
        System.arraycopy(mDrawables, 0, next, 0, mDrawables.length);
        System.arraycopy(mIds, 0, nextIds, 0, mIds.length);
        next[mDrawables.length] = a0;
        nextIds[mDrawables.length] = -1;
        if (a0 != null) a0.setCallback(this);
        mDrawables = next;
        mIds = nextIds;
        return next.length - 1;
    }

    public android.graphics.drawable.Drawable findDrawableByLayerId(int a0) {
        int idx = findIndexByLayerId(a0);
        return idx < 0 ? null : mDrawables[idx];
    }

    public void setId(int a0, int a1) {
        if (mIds == null || a0 < 0 || a0 >= mIds.length) return;
        mIds[a0] = a1;
    }

    public int getId(int a0) {
        if (mIds == null || a0 < 0 || a0 >= mIds.length) return -1;
        return mIds[a0];
    }

    public int getNumberOfLayers() {
        return mDrawables == null ? 0 : mDrawables.length;
    }

    public boolean setDrawableByLayerId(int a0, android.graphics.drawable.Drawable a1) {
        int idx = findIndexByLayerId(a0);
        if (idx < 0) return false;
        setDrawable(idx, a1);
        return true;
    }

    public int findIndexByLayerId(int a0) {
        if (mIds == null) return -1;
        for (int i = 0; i < mIds.length; i++) {
            if (mIds[i] == a0) return i;
        }
        return -1;
    }

    public void setDrawable(int a0, android.graphics.drawable.Drawable a1) {
        if (mDrawables == null || a0 < 0 || a0 >= mDrawables.length) return;
        mDrawables[a0] = a1;
        if (a1 != null) {
            a1.setCallback(this);
            a1.setBounds(getBounds());
        }
        invalidateSelf();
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
        invalidateSelf();
    }

    public void scheduleDrawable(android.graphics.drawable.Drawable a0, java.lang.Runnable a1, long a2) {
        scheduleSelf(a1, a2);
    }

    public void unscheduleDrawable(android.graphics.drawable.Drawable a0, java.lang.Runnable a1) {
        unscheduleSelf(a1);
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
        if (mDrawables != null) {
            for (Drawable d : mDrawables) {
                if (d != null) d.setAlpha(a0);
            }
        }
        invalidateSelf();
    }

    public int getAlpha() {
        return mDrawables != null && mDrawables.length > 0 && mDrawables[0] != null
                ? mDrawables[0].getAlpha() : 255;
    }

    public void setColorFilter(android.graphics.ColorFilter a0) {
        if (mDrawables != null) {
            for (Drawable d : mDrawables) {
                if (d != null) d.setColorFilter(a0);
            }
        }
        invalidateSelf();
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
        if (mDrawables != null && a0 != null) {
            for (Drawable d : mDrawables) {
                if (d != null) d.setBounds(a0);
            }
        }
    }

    public int getIntrinsicWidth() {
        int max = 0;
        if (mDrawables != null) {
            for (Drawable d : mDrawables) {
                if (d != null) max = Math.max(max, d.getIntrinsicWidth());
            }
        }
        return max;
    }

    public int getIntrinsicHeight() {
        int max = 0;
        if (mDrawables != null) {
            for (Drawable d : mDrawables) {
                if (d != null) max = Math.max(max, d.getIntrinsicHeight());
            }
        }
        return max;
    }

    public android.graphics.drawable.Drawable.ConstantState getConstantState() {
        return new android.graphics.drawable.Drawable.ConstantState() {
            @Override
            public Drawable newDrawable() {
                return LayerDrawable.this;
            }
        };
    }

    public android.graphics.drawable.Drawable mutate() {
        if (mDrawables != null) {
            for (Drawable d : mDrawables) {
                if (d != null) d.mutate();
            }
        }
        return this;
    }

    @Override
    public void setBounds(int left, int top, int right, int bottom) {
        super.setBounds(left, top, right, bottom);
        if (mDrawables != null) {
            for (Drawable d : mDrawables) {
                if (d != null) d.setBounds(left, top, right, bottom);
            }
        }
    }



    public boolean onLayoutDirectionChanged(int a0) {
        return false;
    }
}
