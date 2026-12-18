package android.graphics;

/**
 * AOSP android.graphics.BitmapShader：用 Bitmap 作为绘制纹理。
 * 字段由 VM 渲染管线（framework/render.cc）读取后交给宿主 Skia 光栅化；
 * local matrix 由基类 Shader.mLocalMatrix 保存。
 */
public class BitmapShader extends Shader {
    Bitmap mBitmap;
    int tileModeX;
    int tileModeY;

    public BitmapShader(Bitmap bitmap, TileMode tileX, TileMode tileY) {
        if (bitmap == null) {
            throw new IllegalArgumentException("bitmap must not be null");
        }
        mBitmap = bitmap;
        tileModeX = tileX == null ? 0 : tileX.ordinal();
        tileModeY = tileY == null ? 0 : tileY.ordinal();
    }

    public BitmapShader(Bitmap bitmap, int tileX, int tileY) {
        if (bitmap == null) {
            throw new IllegalArgumentException("bitmap must not be null");
        }
        mBitmap = bitmap;
        tileModeX = tileX;
        tileModeY = tileY;
    }
}
