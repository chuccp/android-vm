package android.graphics;

import android.hardware.HardwareBuffer;

import java.io.OutputStream;

/**
 * 位图（AOSP android.graphics.Bitmap 公开面；§31.7 C 档 lib——「lib Java + native
 * 缝」形态：像素缓冲存 Java int[]（ARGB_8888），Canvas.drawBitmap 经字段缝读取）。
 *
 * <p>布局契约：mBuffer = width×height ARGB int（行优先）；native 渲染缝
 * （framework/render.cc）经 FindInstanceField("mBuffer"/"mWidth"/"mHeight") 消费。
 * 编解码（BitmapFactory 真解码）后置。
 */
public final class Bitmap {
    public enum Config {
        ALPHA_8,
        RGB_565,
        ARGB_4444,
        ARGB_8888,
        RGBA_F16,
        HARDWARE
    }

    public enum CompressFormat {
        JPEG,
        PNG,
        WEBP
    }

    int mWidth;
    int mHeight;
    Config mConfig = Config.ARGB_8888;
    int[] mBuffer;
    boolean mRecycled;
    boolean mImmutable;
    boolean mHasAlpha = true;
    int mDensity = 160;
    byte[] mEncodedBytes;
    ColorSpace sColorSpace;

    Bitmap(int width, int height, Config config) {
        this.mWidth = Math.max(0, width);
        this.mHeight = Math.max(0, height);
        this.mConfig = config != null ? config : Config.ARGB_8888;
        this.mBuffer = new int[this.mWidth * this.mHeight];
    }

    public static Bitmap createBitmap(int width, int height, Config config) {
        return new Bitmap(width, height, config);
    }

    public static Bitmap createBitmap(int width, int height, Config config, boolean hasAlpha) {
        Bitmap b = new Bitmap(width, height, config);
        b.mHasAlpha = hasAlpha;
        return b;
    }

    public static Bitmap createBitmap(Bitmap source) {
        return createBitmap(source, 0, 0, source != null ? source.mWidth : 0,
                source != null ? source.mHeight : 0);
    }

    public static Bitmap createBitmap(Picture source) {
        return new Bitmap(1, 1, Config.ARGB_8888);
    }

    public static Bitmap createBitmap(Bitmap source, int x, int y, int width, int height) {
        if (source == null) throw new NullPointerException("source == null");
        Bitmap b = new Bitmap(width, height, source.mConfig);
        for (int row = 0; row < height; row++) {
            for (int col = 0; col < width; col++) {
                int sx = x + col;
                int sy = y + row;
                if (sx >= 0 && sx < source.mWidth && sy >= 0 && sy < source.mHeight
                        && !source.mRecycled) {
                    b.mBuffer[row * width + col] = source.mBuffer[sy * source.mWidth + sx];
                }
            }
        }
        return b;
    }

    public static Bitmap createBitmap(Bitmap source, int x, int y, int width, int height,
                                      Matrix m, boolean filter) {
        return createBitmap(source, x, y, width, height);
    }

    public static Bitmap createBitmap(int[] colors, int width, int height, Config config) {
        Bitmap b = new Bitmap(width, height, config);
        if (colors != null) {
            int n = Math.min(colors.length, b.mBuffer.length);
            System.arraycopy(colors, 0, b.mBuffer, 0, n);
        }
        return b;
    }

    public static Bitmap createScaledBitmap(Bitmap src, int dstWidth, int dstHeight,
                                            boolean filter) {
        if (src == null) throw new NullPointerException("src == null");
        Bitmap b = new Bitmap(dstWidth, dstHeight, src.mConfig);
        for (int y = 0; y < dstHeight; y++) {
            int sy = src.mHeight == 0 ? 0 : y * src.mHeight / dstHeight;
            for (int x = 0; x < dstWidth; x++) {
                int sx = src.mWidth == 0 ? 0 : x * src.mWidth / dstWidth;
                if (!src.mRecycled && sy < src.mHeight && sx < src.mWidth) {
                    b.mBuffer[y * dstWidth + x] = src.mBuffer[sy * src.mWidth + sx];
                }
            }
        }
        return b;
    }

    public int getWidth() {
        return this.mWidth;
    }

    void setEncodedBytes(byte[] bytes) {
        mEncodedBytes = bytes;
    }

    byte[] getEncodedBytes() {
        return mEncodedBytes;
    }

    public int getHeight() {
        return this.mHeight;
    }

    public Config getConfig() {
        return this.mConfig;
    }

    public int getRowBytes() {
        return this.mWidth * bytesPerPixel();
    }

    public int getByteCount() {
        return this.mBuffer != null ? this.mBuffer.length * bytesPerPixel() : 0;
    }

    public int getAllocationByteCount() {
        return getByteCount();
    }

    public void setDensity(int density) {
        this.mDensity = density;
    }

    public int getDensity() {
        return this.mDensity;
    }

    public int getScaledWidth(int targetDensity) {
        return this.mWidth;
    }

    public int getScaledHeight(int targetDensity) {
        return this.mHeight;
    }

    public int getPixel(int x, int y) {
        checkRecycled();
        if (x < 0 || y < 0 || x >= this.mWidth || y >= this.mHeight) {
            throw new IllegalArgumentException("x/y out of bounds");
        }
        return this.mBuffer[y * this.mWidth + x];
    }

    public void setPixel(int x, int y, int color) {
        checkRecycled();
        if (x < 0 || y < 0 || x >= this.mWidth || y >= this.mHeight) {
            throw new IllegalArgumentException("x/y out of bounds");
        }
        this.mBuffer[y * this.mWidth + x] = color;
    }

    public void getPixels(int[] pixels, int offset, int stride, int x, int y,
                          int width, int height) {
        checkRecycled();
        if (pixels == null) throw new NullPointerException("pixels == null");
        for (int row = 0; row < height; row++) {
            int srcBase = (y + row) * this.mWidth + x;
            int dstBase = offset + row * stride;
            for (int col = 0; col < width; col++) {
                pixels[dstBase + col] = this.mBuffer[srcBase + col];
            }
        }
    }

    public void setPixels(int[] pixels, int offset, int stride, int x, int y,
                          int width, int height) {
        checkRecycled();
        if (pixels == null) throw new NullPointerException("pixels == null");
        for (int row = 0; row < height; row++) {
            int dstBase = (y + row) * this.mWidth + x;
            int srcBase = offset + row * stride;
            for (int col = 0; col < width; col++) {
                this.mBuffer[dstBase + col] = pixels[srcBase + col];
            }
        }
    }

    public void eraseColor(int color) {
        checkRecycled();
        for (int i = 0; i < this.mBuffer.length; i++) {
            this.mBuffer[i] = color;
        }
    }

    public Bitmap copy(Config config, boolean isMutable) {
        checkRecycled();
        Bitmap b = new Bitmap(this.mWidth, this.mHeight, config != null ? config : this.mConfig);
        b.mHasAlpha = this.mHasAlpha;
        b.mImmutable = !isMutable;
        System.arraycopy(this.mBuffer, 0, b.mBuffer, 0, this.mBuffer.length);
        return b;
    }

    public boolean compress(CompressFormat format, int quality, OutputStream stream) {
        checkRecycled();
        // 编码缝后置：语义骨架不产码流。
        return false;
    }

    public Bitmap extractAlpha() {
        checkRecycled();
        return copy(this.mConfig, true);
    }

    private int bytesPerPixel() {
        if (mConfig == Config.ALPHA_8) return 1;
        if (mConfig == Config.RGB_565 || mConfig == Config.ARGB_4444) return 2;
        return 4;
    }

    public void copyPixelsFromBuffer(java.nio.Buffer src) {
        checkRecycled();
        if (!(src instanceof java.nio.ByteBuffer)) {
            throw new IllegalArgumentException("src must be a ByteBuffer");
        }
        java.nio.ByteBuffer bb = (java.nio.ByteBuffer) src;
        int bpp = bytesPerPixel();
        long required = (long) mWidth * mHeight * bpp;
        if (bb.remaining() < required) {
            throw new RuntimeException("Buffer not large enough for pixels");
        }
        if (mConfig == Config.RGB_565) {
            for (int i = 0; i < mBuffer.length; i++) {
                int lo = bb.get() & 0xff;
                int hi = bb.get() & 0xff;
                int v = lo | (hi << 8);
                int r = (v >> 11) & 0x1f;
                int g = (v >> 5) & 0x3f;
                int b = v & 0x1f;
                r = (r << 3) | (r >> 2);
                g = (g << 2) | (g >> 4);
                b = (b << 3) | (b >> 2);
                mBuffer[i] = 0xff000000 | (r << 16) | (g << 8) | b;
            }
        } else if (mConfig == Config.ARGB_4444) {
            for (int i = 0; i < mBuffer.length; i++) {
                int lo = bb.get() & 0xff;
                int hi = bb.get() & 0xff;
                int v = lo | (hi << 8);
                int a = (v >> 12) & 0xf;
                int r = (v >> 8) & 0xf;
                int g = (v >> 4) & 0xf;
                int b = v & 0xf;
                a = (a << 4) | a;
                r = (r << 4) | r;
                g = (g << 4) | g;
                b = (b << 4) | b;
                mBuffer[i] = (a << 24) | (r << 16) | (g << 8) | b;
            }
        } else if (mConfig == Config.ALPHA_8) {
            for (int i = 0; i < mBuffer.length; i++) {
                int a = bb.get() & 0xff;
                mBuffer[i] = a << 24;
            }
        } else {
            for (int i = 0; i < mBuffer.length; i++) {
                int r = bb.get() & 0xff;
                int g = bb.get() & 0xff;
                int b = bb.get() & 0xff;
                int a = bb.get() & 0xff;
                mBuffer[i] = (a << 24) | (r << 16) | (g << 8) | b;
            }
        }
    }

    public void copyPixelsToBuffer(java.nio.Buffer dst) {
        checkRecycled();
        if (!(dst instanceof java.nio.ByteBuffer)) {
            throw new IllegalArgumentException("dst must be a ByteBuffer");
        }
        java.nio.ByteBuffer bb = (java.nio.ByteBuffer) dst;
        int bpp = bytesPerPixel();
        long required = (long) mWidth * mHeight * bpp;
        if (bb.remaining() < required) {
            throw new RuntimeException("Buffer not large enough for pixels");
        }
        if (mConfig == Config.RGB_565) {
            for (int i = 0; i < mBuffer.length; i++) {
                int c = mBuffer[i];
                int r = (c >> 19) & 0x1f;
                int g = (c >> 10) & 0x3f;
                int b = (c >> 3) & 0x1f;
                int v = (r << 11) | (g << 5) | b;
                bb.put((byte) (v & 0xff));
                bb.put((byte) ((v >> 8) & 0xff));
            }
        } else if (mConfig == Config.ALPHA_8) {
            for (int i = 0; i < mBuffer.length; i++) {
                bb.put((byte) ((mBuffer[i] >>> 24) & 0xff));
            }
        } else {
            for (int i = 0; i < mBuffer.length; i++) {
                int c = mBuffer[i];
                bb.put((byte) ((c >> 16) & 0xff));
                bb.put((byte) ((c >> 8) & 0xff));
                bb.put((byte) (c & 0xff));
                bb.put((byte) ((c >>> 24) & 0xff));
            }
        }
    }

    public boolean hasAlpha() {
        return this.mHasAlpha;
    }

    public void setHasAlpha(boolean hasAlpha) {
        this.mHasAlpha = hasAlpha;
    }

    public void recycle() {
        this.mRecycled = true;
        this.mBuffer = null;
    }

    public boolean isRecycled() {
        return this.mRecycled;
    }

    public boolean isMutable() {
        return !this.mRecycled && !this.mImmutable;
    }

    public void prepareToDraw() {
        checkRecycled();
    }

    public ColorSpace getColorSpace() {
        return sColorSpace != null ? sColorSpace : ColorSpace.get(ColorSpace.Named.SRGB);
    }

    public void setColorSpace(ColorSpace colorSpace) {
        sColorSpace = colorSpace;
    }

    public HardwareBuffer getHardwareBuffer() {
        return null;
    }

    public byte[] getNinePatchChunk() {
        return null;
    }

    public boolean isNinePatchChunk() {
        return false;
    }

    public void setPremultiplied(boolean premultiplied) {
    }

    private void checkRecycled() {
        if (this.mRecycled) {
            throw new IllegalStateException("Bitmap is recycled");
        }
    }

    @Override
    public String toString() {
        return "Bitmap(" + this.mWidth + "x" + this.mHeight + " " + this.mConfig + ")";
    }
}
