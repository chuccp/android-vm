package android.graphics.drawable;

import android.content.res.ColorStateList;
import android.content.res.Resources;
import android.graphics.Bitmap;
import android.graphics.BlendMode;
import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.Insets;
import android.graphics.NinePatch;
import android.graphics.Outline;
import android.graphics.Paint;
import android.graphics.Rect;
import android.graphics.Region;

/**
 * Minimal AOSP android.graphics.drawable.NinePatchDrawable.
 *
 * <p>Framework code commonly type-checks drawables with {@code instanceof
 * NinePatchDrawable} (for example when applying ImageView/Drawee rounding).
 * This implementation keeps the source bitmap/patch and draws the source
 * bitmap when asked, so nine-patch resources degrade gracefully to a normal
 * bitmap instead of failing class resolution.
 */
public class NinePatchDrawable extends Drawable {
    public Bitmap mBitmap;
    private final NinePatch mPatch;
    private final Paint mPaint = new Paint();
    private int mAlpha = 255;
    private boolean mAutoMirrored;
    private boolean mFilterBitmap;

    public NinePatchDrawable(Bitmap bitmap, byte[] chunk, Rect padding, String srcName) {
        this(new NinePatch(bitmap, chunk, srcName));
    }

    public NinePatchDrawable(Resources res, Bitmap bitmap, byte[] chunk, Rect padding, String srcName) {
        this(new NinePatch(bitmap, chunk, srcName));
    }

    public NinePatchDrawable(NinePatch patch) {
        mPatch = patch;
        mBitmap = patch != null ? patch.getBitmap() : null;
    }

    public NinePatchDrawable(Resources res, NinePatch patch) {
        this(patch);
    }

    public void setTargetDensity(Canvas canvas) {
    }

    public void setTargetDensity(android.util.DisplayMetrics metrics) {
    }

    public void setTargetDensity(int density) {
    }

    @Override
    public void draw(Canvas canvas) {
        if (canvas == null || mBitmap == null) return;
        Rect b = getBounds();
        canvas.drawBitmap(mBitmap, b.left, b.top, mPaint);
    }

    @Override
    public int getChangingConfigurations() {
        return 0;
    }

    @Override
    public boolean getPadding(Rect padding) {
        if (padding != null) padding.set(0, 0, 0, 0);
        return false;
    }

    public void getOutline(Outline outline) {
    }

    public Insets getOpticalInsets() {
        return Insets.NONE;
    }

    @Override
    public void setAlpha(int alpha) {
        mAlpha = alpha;
        mPaint.setAlpha(alpha);
    }

    @Override
    public int getAlpha() {
        return mAlpha;
    }

    @Override
    public void setColorFilter(ColorFilter colorFilter) {
        mPaint.setColorFilter(colorFilter);
    }

    @Override
    public void setTintList(ColorStateList tint) {
    }

    @Override
    public void setTintBlendMode(BlendMode blendMode) {
    }

    @Override
    public void setDither(boolean dither) {
    }

    @Override
    public void setAutoMirrored(boolean mirrored) {
        mAutoMirrored = mirrored;
    }

    @Override
    public boolean isAutoMirrored() {
        return mAutoMirrored;
    }

    @Override
    public void setFilterBitmap(boolean filter) {
        mFilterBitmap = filter;
    }

    @Override
    public boolean isFilterBitmap() {
        return mFilterBitmap;
    }

    @Override
    public void applyTheme(Resources.Theme t) {
    }

    @Override
    public boolean canApplyTheme() {
        return false;
    }

    public Paint getPaint() {
        return mPaint;
    }

    @Override
    public int getIntrinsicWidth() {
        return mBitmap != null ? mBitmap.getWidth() : -1;
    }

    @Override
    public int getIntrinsicHeight() {
        return mBitmap != null ? mBitmap.getHeight() : -1;
    }

    @Override
    public int getOpacity() {
        return -3; // PixelFormat.TRANSLUCENT
    }

    @Override
    public Region getTransparentRegion() {
        return null;
    }

    @Override
    public ConstantState getConstantState() {
        return null;
    }
}