package android.graphics.drawable;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.PorterDuff;
import android.graphics.Rect;
import android.graphics.Region;

/**
 * 可绘制基类（AOSP android.graphics.drawable.Drawable 公开面；§31.7 C 档 lib——
 * 复杂类禁 native）。字段态 = bounds/alpha/level/state/callback/visible；
 * draw 默认空实现（子类/桥接渲染层落像素）。
 */
public abstract class Drawable {

    /** 回调接口（invalidate/schedule/unschedule 缝；AOSP Drawable.Callback）。 */
    public interface Callback {
        void invalidateDrawable(Drawable who);

        void scheduleDrawable(Drawable who, Runnable what, long when);

        void unscheduleDrawable(Drawable who, Runnable what);
    }

    /** 常量态（AOSP Drawable.ConstantState；newDrawable 面）。 */
    public abstract static class ConstantState {
        public abstract Drawable newDrawable();

        public int getChangingConfigurations() {
            return 0;
        }
    }

    private final Rect mBounds = new Rect();
    private Callback mCallback;
    private int[] mStateSet = StateSet.WILD_CARD;
    private boolean mVisible = true;
    private int mAlpha = 255;
    private int mLevel;
    private int mChangingConfigurations;
    private ColorFilter mColorFilter;
    private int mColorFilterColor;
    private android.graphics.BlendMode mTintBlendMode;
    // AOSP Drawable 着色面：setTint/setTintList 的当前结果落在 mTintColor，
    // 并同步到 mColorFilterColor（桥接侧 imageTint 读它）。stateful ColorStateList
    // 在 setState 时按新状态重解析。
    private android.content.res.ColorStateList mTintList;
    private int mTintColor;
    private PorterDuff.Mode mTintMode = PorterDuff.Mode.SRC_IN;
    // Guest 侧内容失效代号：invalidateSelf()/状态 setter 推进；原生快照把它纳入
    // 自定义 Drawable 光栅缓存键，静态 Drawable 跨帧命中、动画/地图内容变更失效。
    private int mContentGeneration;
    // 实例身份：光栅缓存键混入它，避免 guest GC 回收旧 Drawable 后新对象复用
    // 同一地址且字段初值相同误命中旧像素（强缓存条目按 32MB LRU 有界回收）。
    private static int sNextInstanceId;
    private final int mInstanceId;

    public Drawable() {
        synchronized (Drawable.class) {
            mInstanceId = ++sNextInstanceId;
        }
    }

    public abstract void draw(Canvas canvas);

    /**
     * Returns the drawable that actually owns the visible content.
     *
     * <p>This runtime does not yet provide DrawableWrapper, so concrete
     * drawables are already their current representation.
     */
    public static Drawable getCurrent(Drawable drawable) {
        return drawable;
    }

    public Drawable getCurrent() {
        return this;
    }

    /**
     * 投影快照辅助：按该 Drawable 自身的 draw(Canvas) 语义光栅化到 width×height
     * ARGB 位图。宿主渲染自定义 Drawable 背景时用它复现真实的 Paint alpha/
     * ColorFilter/xfermode/clip 等效果，而不是直接拿内部遮罩 Bitmap 当结果。
     */
    public Bitmap __nestvmRasterize(int width, int height) {
        if (width <= 0 || height <= 0) return null;
        Bitmap bitmap = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888);
        Canvas canvas = new Canvas(bitmap);
        int l = mBounds.left;
        int t = mBounds.top;
        int r = mBounds.right;
        int b = mBounds.bottom;
        boolean changed = l != 0 || t != 0 || r != width || b != height;
        if (changed) setBounds(0, 0, width, height);
        try {
            draw(canvas);
        } finally {
            if (changed) setBounds(l, t, r, b);
        }
        return bitmap;
    }

    /**
     * AOSP Drawable.createFromXml：XML drawable 解析归宿主资源桥；当前返回
     * 空 ColorDrawable 占位，避免 framework 资源链 NoSuchMethodError。
     */
    public static Drawable createFromXml(android.content.res.Resources resources,
                                         org.xmlpull.v1.XmlPullParser parser)
            throws org.xmlpull.v1.XmlPullParserException, java.io.IOException {
        return new ColorDrawable(0);
    }

    public void setBounds(int left, int top, int right, int bottom) {
        this.mBounds.set(left, top, right, bottom);
        onBoundsChange(this.mBounds);
    }

    public void setBounds(Rect bounds) {
        if (bounds != null) {
            setBounds(bounds.left, bounds.top, bounds.right, bounds.bottom);
        }
    }

    public final Rect getBounds() {
        return this.mBounds;
    }

    /** AOSP Drawable.copyBounds：返回 bounds 的副本，调用方修改副本不影响本对象。 */
    public Rect copyBounds() {
        return new Rect(this.mBounds);
    }

    /** AOSP Drawable.copyBounds(Rect)：把 bounds 写入调用方提供的 Rect。 */
    public void copyBounds(Rect bounds) {
        if (bounds != null) {
            bounds.set(this.mBounds);
        }
    }

    public final Rect getDirtyBounds() {
        return this.mBounds;
    }

    protected void onBoundsChange(Rect bounds) {
    }

    public void setChangingConfigurations(int configs) {
        this.mChangingConfigurations = configs;
    }

    public int getChangingConfigurations() {
        return this.mChangingConfigurations;
    }

    public void setCallback(Callback cb) {
        this.mCallback = cb;
    }

    public Callback getCallback() {
        return this.mCallback;
    }

    public void invalidateSelf() {
        this.mContentGeneration++;
        if (this.mCallback != null) {
            this.mCallback.invalidateDrawable(this);
        }
    }

    public void scheduleSelf(Runnable what, long when) {
        if (this.mCallback != null) {
            this.mCallback.scheduleDrawable(this, what, when);
        }
    }

    public void unscheduleSelf(Runnable what) {
        if (this.mCallback != null) {
            this.mCallback.unscheduleDrawable(this, what);
        }
    }

    public int getAlpha() {
        return this.mAlpha;
    }

    public void setAlpha(int alpha) {
        this.mAlpha = alpha;
    }

    public void setColorFilter(ColorFilter colorFilter) {
        this.mColorFilter = colorFilter;
    }

    public void setColorFilter(int color, PorterDuff.Mode mode) {
        this.mColorFilterColor = color;
    }

    public ColorFilter getColorFilter() {
        return this.mColorFilter;
    }

    public void clearColorFilter() {
        this.mColorFilter = null;
        this.mColorFilterColor = 0;
    }

    public void setDither(boolean dither) {
    }

    public void setFilterBitmap(boolean filter) {
    }

    public boolean isFilterBitmap() {
        return false;
    }

    public ConstantState getConstantState() {
        return null;
    }

    public Drawable mutate() {
        return this;
    }

    public int[] getState() {
        return this.mStateSet;
    }

    public boolean setState(int[] stateSet) {
        int[] next = stateSet != null ? stateSet : StateSet.WILD_CARD;
        boolean changed = !java.util.Arrays.equals(this.mStateSet, next);
        this.mStateSet = next;
        if (mTintList != null) {
            int color = mTintList.getColorForState(next, mTintList.getDefaultColor());
            if (color != mTintColor) {
                mTintColor = color;
                mColorFilterColor = color;
                changed = true;
            }
        }
        return changed;
    }

    public void jumpToCurrentState() {
    }

    public boolean isStateful() {
        return mTintList != null && mTintList.isStateful();
    }

    public boolean setVisible(boolean visible, boolean restart) {
        boolean changed = this.mVisible != visible;
        this.mVisible = visible;
        return changed;
    }

    public boolean isVisible() {
        return this.mVisible;
    }

    public int getOpacity() {
        return android.graphics.PixelFormat.TRANSLUCENT;
    }

    public Region getTransparentRegion() {
        return null;
    }

    public boolean getPadding(Rect padding) {
        if (padding != null) padding.set(0, 0, 0, 0);
        return false;
    }

    public int getIntrinsicWidth() {
        return -1;
    }

    public int getIntrinsicHeight() {
        return -1;
    }

    public int getMinimumWidth() {
        return 0;
    }

    public int getMinimumHeight() {
        return 0;
    }

    public void getHotspotBounds(Rect outRect) {
        return;
    }

    public void setHotspot(float x, float y) {
    }

    public void setHotspotBounds(int left, int top, int right, int bottom) {
    }

    public boolean setLevel(int level) {
        this.mLevel = level;
        return false;
    }

    public final int getLevel() {
        return this.mLevel;
    }

    public boolean onLayoutDirectionChanged(int layoutDirection) {
        return false;
    }

    public void setAutoMirrored(boolean mirrored) {
    }

    public boolean isAutoMirrored() {
        return false;
    }

    public void applyTheme(android.content.res.Resources.Theme t) {
    }

    public boolean canApplyTheme() {
        return false;
    }

    public void setTint(int tintColor) {
        mTintList = null;
        mTintColor = tintColor;
        mColorFilterColor = tintColor;
        invalidateSelf();
    }

    public void setTintList(android.content.res.ColorStateList tint) {
        mTintList = tint;
        if (tint != null) {
            mTintColor = tint.getColorForState(getState(), tint.getDefaultColor());
            mColorFilterColor = mTintColor;
        } else {
            mColorFilterColor = 0;
        }
        invalidateSelf();
    }

    public void setTintMode(PorterDuff.Mode tintMode) {
        mTintMode = tintMode != null ? tintMode : PorterDuff.Mode.SRC_IN;
    }

    public void setTintBlendMode(android.graphics.BlendMode blendMode) {
        mTintBlendMode = blendMode;
        invalidateSelf();
    }

    public android.graphics.BlendMode getTintBlendMode() {
        return mTintBlendMode;
    }

    @Override
    public String toString() {
        return getClass().getSimpleName() + "(" + this.mBounds.toShortString() + ")";
    }
}
