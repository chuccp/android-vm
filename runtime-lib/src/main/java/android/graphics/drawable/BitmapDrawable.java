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
    private int mTargetDensity = 160;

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

    public void setTileModeX(Shader.TileMode mode) {
        mTileModeX = mode;
    }

    public void setTileModeY(Shader.TileMode mode) {
        mTileModeY = mode;
    }

    @Override
    public void draw(Canvas canvas) {
        if (canvas == null || mBitmap == null) return;
        Rect bounds = getBounds();
        if (bounds.isEmpty()) return;
        // AOSP BitmapDrawable 默认按 bounds 缩放位图（tileMode 关闭时），
        // 不能按 intrinsic 尺寸画在 bounds 左上角。
        canvas.drawBitmap(mBitmap, null, bounds, mPaint);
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
