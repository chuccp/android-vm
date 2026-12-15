package android.graphics.drawable;

import android.content.res.Resources;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.Paint;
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

    public BitmapDrawable() {
    }

    public BitmapDrawable(Bitmap bitmap) {
        mBitmap = bitmap;
    }

    public BitmapDrawable(Resources res, Bitmap bitmap) {
        mBitmap = bitmap;
    }

    public Bitmap getBitmap() {
        return mBitmap;
    }

    public Paint getPaint() {
        return mPaint;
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
        canvas.drawBitmap(mBitmap, getBounds().left, getBounds().top, mPaint);
    }

    @Override
    public ConstantState getConstantState() {
        return null;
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
