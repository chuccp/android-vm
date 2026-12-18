package android.graphics;

/**
 * Minimal AOSP android.graphics.NinePatch value object.
 *
 * <p>Holds the source bitmap and chunk metadata so framework/widget code that
 * type-checks or wraps nine-patch resources can run; pixel stretch rendering
 * falls back to drawing the source bitmap when requested.
 */
public class NinePatch {
    private final Bitmap mBitmap;
    private final byte[] mChunk;
    private Paint mPaint;
    private String mName;
    private int mDensity = 0;

    public NinePatch(Bitmap bitmap, byte[] chunk) {
        this(bitmap, chunk, null);
    }

    public NinePatch(Bitmap bitmap, byte[] chunk, String srcName) {
        mBitmap = bitmap;
        mChunk = chunk;
        mName = srcName;
    }

    public String getName() {
        return mName;
    }

    public Paint getPaint() {
        return mPaint;
    }

    public void setPaint(Paint paint) {
        mPaint = paint;
    }

    public Bitmap getBitmap() {
        return mBitmap;
    }

    public void draw(Canvas canvas, RectF location) {
        if (canvas == null || mBitmap == null || location == null) return;
        canvas.drawBitmap(mBitmap, location.left, location.top, mPaint);
    }

    public void draw(Canvas canvas, Rect location) {
        if (canvas == null || mBitmap == null || location == null) return;
        canvas.drawBitmap(mBitmap, location.left, location.top, mPaint);
    }

    public void draw(Canvas canvas, Rect location, Paint paint) {
        if (canvas == null || mBitmap == null || location == null) return;
        canvas.drawBitmap(mBitmap, location.left, location.top, paint != null ? paint : mPaint);
    }

    public int getDensity() {
        return mDensity;
    }

    public int getWidth() {
        return mBitmap != null ? mBitmap.getWidth() : 0;
    }

    public int getHeight() {
        return mBitmap != null ? mBitmap.getHeight() : 0;
    }

    public final boolean hasAlpha() {
        return mBitmap != null && mBitmap.hasAlpha();
    }

    public final Region getTransparentRegion(Rect bounds) {
        return null;
    }

    public static boolean isNinePatchChunk(byte[] chunk) {
        return chunk != null && chunk.length >= 4;
    }
}