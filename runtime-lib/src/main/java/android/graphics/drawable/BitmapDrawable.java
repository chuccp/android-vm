package android.graphics.drawable;

import android.content.res.Resources;
import android.util.DisplayMetrics;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.Paint;
import android.graphics.Rect;
import android.graphics.Shader;

/**
 * Minimal AOSP android.graphics.drawable.BitmapDrawable.
 *
 * <p>The guest render bridge reads the {@code mBitmap} field directly, so an
 * ImageView holding one of these drawables displays the decoded bitmap. The
 * canvas implementation here also covers ordinary guest-side drawing.
 */
public class BitmapDrawable extends Drawable {

    public Bitmap mBitmap;
    private final Paint mPaint = new Paint();
    private Shader.TileMode mTileModeX;
    private Shader.TileMode mTileModeY;
    private int mTargetDensity = android.content.VmContext.densityDpi() > 0
            ? android.content.VmContext.densityDpi()
            : DisplayMetrics.DENSITY_DEVICE_STABLE;
    private int mGravity = android.view.Gravity.FILL;
    public int mNinePatchPaddingLeft;
    public int mNinePatchPaddingTop;
    public int mNinePatchPaddingRight;
    public int mNinePatchPaddingBottom;

    public BitmapDrawable() {
    }

    public BitmapDrawable(Bitmap bitmap) {
        mBitmap = bitmap;
    }

    public BitmapDrawable(Resources res, Bitmap bitmap) {
        mBitmap = bitmap;
        if (res != null) setTargetDensity(res);
    }

    public Bitmap getBitmap() {
        return mBitmap;
    }

    public Paint getPaint() {
        return mPaint;
    }

    public void setTargetDensity(int density) {
        if (density != 0) mTargetDensity = density;
    }

    public void setTargetDensity(Resources res) {
        if (res != null && res.getDisplayMetrics() != null) {
            setTargetDensity(res.getDisplayMetrics().densityDpi);
        }
    }

    public void setTargetDensity(DisplayMetrics metrics) {
        if (metrics != null) setTargetDensity(metrics.densityDpi);
    }

    public int getTargetDensity() {
        return mTargetDensity;
    }

    public void setDensity(int density) {
        setTargetDensity(density);
    }

    public void setGravity(int gravity) {
        if (mGravity != gravity) {
            mGravity = gravity;
            invalidateSelf();
        }
    }

    public int getGravity() {
        return mGravity;
    }

    @Override
    public void setFilterBitmap(boolean filter) {
        mPaint.setFilterBitmap(filter);
        invalidateSelf();
    }

    @Override
    public boolean isFilterBitmap() {
        return mPaint.isFilterBitmap();
    }

    public void setTileModeX(Shader.TileMode mode) {
        mTileModeX = mode;
    }

    public void setTileModeY(Shader.TileMode mode) {
        mTileModeY = mode;
    }

    private final Rect mDstRect = new Rect();

    @Override
    public void draw(Canvas canvas) {
        if (canvas == null || mBitmap == null) return;
        Rect bounds = getBounds();
        if (bounds.isEmpty()) return;
        // AOSP BitmapDrawable：按 gravity 在 bounds 内定位 intrinsic 尺寸后的位图；
        // 默认 Gravity.FILL 铺满 bounds，CENTER/BOTTOM 等按 Gravity.apply 对齐。
        if (mGravity == android.view.Gravity.FILL) {
            canvas.drawBitmap(mBitmap, null, bounds, mPaint);
            return;
        }
        int iw = getIntrinsicWidth();
        int ih = getIntrinsicHeight();
        if (iw <= 0 || ih <= 0) return;
        android.view.Gravity.apply(mGravity, iw, ih, bounds, mDstRect);
        if (mDstRect.isEmpty()) return;
        canvas.drawBitmap(mBitmap, null, mDstRect, mPaint);
    }

    @Override
    public ConstantState getConstantState() {
        return null;
    }

    @Override
    public int getIntrinsicWidth() {
        return mBitmap != null ? mBitmap.getScaledWidth(mTargetDensity) : -1;
    }

    @Override
    public int getIntrinsicHeight() {
        return mBitmap != null ? mBitmap.getScaledHeight(mTargetDensity) : -1;
    }

    @Override
    public boolean getPadding(Rect padding) {
        if (padding == null) return false;
        if (mNinePatchPaddingLeft != 0 || mNinePatchPaddingTop != 0
                || mNinePatchPaddingRight != 0 || mNinePatchPaddingBottom != 0) {
            padding.set(mNinePatchPaddingLeft, mNinePatchPaddingTop,
                    mNinePatchPaddingRight, mNinePatchPaddingBottom);
            return true;
        }
        padding.set(0, 0, 0, 0);
        return false;
    }

    @Override
    public void setAlpha(int alpha) {
        mPaint.setAlpha(alpha);
    }

    @Override
    public void setColorFilter(ColorFilter colorFilter) {
        mPaint.setColorFilter(colorFilter);
    }

    @Override
    public int getOpacity() {
        return -3; // PixelFormat.TRANSLUCENT
    }
}
