package android.graphics;

import android.hardware.HardwareBuffer;

import java.io.OutputStream;

/**
 * 位图（AOSP android.graphics.Bitmap 公开面）。
 *
 * <p>像素存储对齐 ART：ARGB_8888 像素由 native 堆持有（mPixels 为原始指针，
 * mPixelCount 为分配容量），Guest 堆中不保存大块像素 int[]，避免每次解码/
 * 重建都产生数 MB Java 堆垃圾与 STW GC；像素缓冲区按 Bitmap 登记到 Heap 的
 * 外部资源表，Bitmap 不可达时随 GC 自动释放，recycle() 显式立即释放。
 */
public final class Bitmap {
    public enum Config {
        ALPHA_8,
        RGB_565,
        ARGB_4444,
        ARGB_8888,
        RGBA_F16,
        RGBA_1010102,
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
    long mPixels;
    int mPixelCount;
    public int mGeneration;
    boolean mRecycled;
    boolean mImmutable;
    boolean mHasAlpha = true;
    int mDensity = defaultDensity();
    byte[] mEncodedBytes;
    ColorSpace sColorSpace;

    // AOSP Bitmap 实例默认密度取设备显示密度（DisplayMetrics.DENSITY_DEVICE_STABLE），
    // 而非固定的 160；否则 BitmapDrawable 按 targetDensity/density 把解码位图放大
    // 设备密度倍，Shader 局部矩阵与绘制区域尺寸不一致。
    private static int defaultDensity() {
        int dpi = android.content.VmContext.densityDpi();
        return dpi > 0 ? dpi : android.util.DisplayMetrics.DENSITY_DEVICE_STABLE;
    }

    Bitmap(int width, int height, Config config) {
        this.mWidth = Math.max(0, width);
        this.mHeight = Math.max(0, height);
        this.mConfig = config != null ? config : Config.ARGB_8888;
        this.mPixelCount = this.mWidth * this.mHeight;
        nativeAllocPixels(this.mPixelCount);
    }

    /** 原始构造：不分配像素，由 native 侧接管已解码缓冲区。 */
    private Bitmap(int width, int height, Config config, boolean raw) {
        this.mWidth = Math.max(0, width);
        this.mHeight = Math.max(0, height);
        this.mConfig = config != null ? config : Config.ARGB_8888;
        this.mPixelCount = this.mWidth * this.mHeight;
    }

    static Bitmap createFromNative(int width, int height, Config config, long pixels) {
        Bitmap b = new Bitmap(width, height, config, true);
        b.nativeAdopt(pixels, b.mPixelCount);
        return b;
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
        b.nativeCropFrom(source, x, y, width, height);
        return b;
    }

    public static Bitmap createBitmap(Bitmap source, int x, int y, int width, int height,
                                      Matrix m, boolean filter) {
        return createBitmap(source, x, y, width, height);
    }

    public static Bitmap createBitmap(int[] colors, int width, int height, Config config) {
        Bitmap b = new Bitmap(width, height, config);
        if (colors != null) {
            b.nativeWriteLinear(colors, colors.length);
        }
        return b;
    }

    public static Bitmap createScaledBitmap(Bitmap src, int dstWidth, int dstHeight,
                                            boolean filter) {
        if (src == null) throw new NullPointerException("src == null");
        Bitmap b = new Bitmap(dstWidth, dstHeight, src.mConfig);
        b.nativeScaledFrom(src, dstWidth, dstHeight);
        return b;
    }

    public int getWidth() {
        return this.mWidth;
    }

    void setEncodedBytes(byte[] bytes) {
        mEncodedBytes = bytes;
        mGeneration++;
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

    /**
     * AOSP Bitmap.reconfigure：在既有像素分配容量内调整逻辑宽高与配置。
     * BitmapPool 会复用更大的位图，再用 reconfigure 把逻辑尺寸收缩到目标大小；
     * 若此处 no-op，后续 Canvas 会按旧尺寸绘制并导致裁剪/错位。
     */
    public void reconfigure(int width, int height, Config config) {
        checkRecycled();
        if (config == null) throw new NullPointerException("config == null");
        if (width <= 0 || height <= 0) {
            throw new IllegalArgumentException("width and height must be > 0");
        }
        int bpp = config == Config.ALPHA_8 ? 1
                : (config == Config.RGB_565 || config == Config.ARGB_4444) ? 2 : 4;
        long required = (long) width * height * bpp;
        long capacity = (long) mPixelCount * 4L;
        if (required > capacity) {
            throw new IllegalArgumentException("new config too large for allocation");
        }
        mWidth = width;
        mHeight = height;
        mConfig = config;
        mGeneration++;
    }

    public int getByteCount() {
        return this.mPixels != 0 ? this.mPixelCount * bytesPerPixel() : 0;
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

    private static int scaleFromDensity(int size, int sourceDensity, int targetDensity) {
        if (size == 0) return 0;
        if (sourceDensity == 0 || targetDensity == 0 ||
                sourceDensity == targetDensity) {
            return size;
        }
        final long scaled = ((long) size * targetDensity +
                (sourceDensity >> 1)) / sourceDensity;
        final int result = (int) scaled;
        return result != 0 ? result : 1;
    }

    public int getScaledWidth(int targetDensity) {
        return scaleFromDensity(this.mWidth, this.mDensity, targetDensity);
    }

    public int getScaledHeight(int targetDensity) {
        return scaleFromDensity(this.mHeight, this.mDensity, targetDensity);
    }

    public int getPixel(int x, int y) {
        checkRecycled();
        if (x < 0 || y < 0 || x >= this.mWidth || y >= this.mHeight) {
            throw new IllegalArgumentException("x/y out of bounds");
        }
        return nativeGetPixelValue(y * this.mWidth + x);
    }

    public void setPixel(int x, int y, int color) {
        checkRecycled();
        if (x < 0 || y < 0 || x >= this.mWidth || y >= this.mHeight) {
            throw new IllegalArgumentException("x/y out of bounds");
        }
        nativeSetPixelValue(y * this.mWidth + x, color);
        mGeneration++;
    }

    public void getPixels(int[] pixels, int offset, int stride, int x, int y,
                          int width, int height) {
        checkRecycled();
        if (pixels == null) throw new NullPointerException("pixels == null");
        nativeReadPixels(pixels, offset, stride, x, y, width, height);
    }

    public void setPixels(int[] pixels, int offset, int stride, int x, int y,
                          int width, int height) {
        checkRecycled();
        if (pixels == null) throw new NullPointerException("pixels == null");
        nativeWritePixels(pixels, offset, stride, x, y, width, height);
        mGeneration++;
    }

    public void eraseColor(int color) {
        checkRecycled();
        nativeFillColor(color, this.mPixelCount);
        mGeneration++;
    }

    public Bitmap copy(Config config, boolean isMutable) {
        checkRecycled();
        Bitmap b = new Bitmap(this.mWidth, this.mHeight, config != null ? config : this.mConfig);
        b.mHasAlpha = this.mHasAlpha;
        b.mImmutable = !isMutable;
        b.nativeCopyFrom(this, this.mWidth * this.mHeight);
        return b;
    }

    public boolean compress(CompressFormat format, int quality, OutputStream stream) {
        checkRecycled();
        if (format == null) throw new NullPointerException("format == null");
        if (stream == null) throw new NullPointerException("stream == null");
        if (quality < 0 || quality > 100) {
            throw new IllegalArgumentException("quality must be 0..100");
        }
        byte[] encoded = nativeCompress(format.ordinal(), quality);
        if (encoded == null) return false;
        try {
            stream.write(encoded);
        } catch (java.io.IOException e) {
            return false;
        }
        return true;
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
        int mode;
        if (mConfig == Config.ALPHA_8) {
            mode = 0;
        } else if (mConfig == Config.RGB_565) {
            mode = 1;
        } else if (mConfig == Config.ARGB_4444) {
            mode = 2;
        } else {
            mode = 3;
        }
        nativeCopyPixelsFromBuffer(bb, mode);
        mGeneration++;
    }

    private native void nativeCopyPixelsFromBuffer(java.nio.ByteBuffer src, int mode);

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
        int count = mPixelCount;
        if (mConfig == Config.RGB_565) {
            for (int i = 0; i < count; i++) {
                int c = nativeGetPixelValue(i);
                int r = (c >> 19) & 0x1f;
                int g = (c >> 10) & 0x3f;
                int b = (c >> 3) & 0x1f;
                int v = (r << 11) | (g << 5) | b;
                bb.put((byte) (v & 0xff));
                bb.put((byte) ((v >> 8) & 0xff));
            }
        } else if (mConfig == Config.ALPHA_8) {
            for (int i = 0; i < count; i++) {
                bb.put((byte) ((nativeGetPixelValue(i) >>> 24) & 0xff));
            }
        } else {
            for (int i = 0; i < count; i++) {
                int c = nativeGetPixelValue(i);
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
        nativeReleasePixels();
        mGeneration++;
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

    // ---- native 像素存储缝（core/bitmap_pixels + builtins Bitmap 绑定）----
    private native byte[] nativeCompress(int format, int quality);
    private native void nativeAllocPixels(int count);
    private native void nativeAdopt(long pixels, int count);
    private native void nativeReleasePixels();
    private native void nativeCopyFrom(Bitmap src, int count);
    private native void nativeCropFrom(Bitmap src, int x, int y, int width, int height);
    private native void nativeScaledFrom(Bitmap src, int dstWidth, int dstHeight);
    private native void nativeFillColor(int color, int count);
    private native void nativeWriteLinear(int[] colors, int count);
    private native int nativeGetPixelValue(int index);
    private native void nativeSetPixelValue(int index, int color);
    private native void nativeReadPixels(int[] pixels, int offset, int stride,
                                         int x, int y, int width, int height);
    private native void nativeWritePixels(int[] pixels, int offset, int stride,
                                          int x, int y, int width, int height);
    native void nativeAdoptOrCopy(long pixels, int count);
    static native void nativeFreeRaw(long pixels);

    @Override
    public String toString() {
        return "Bitmap(" + this.mWidth + "x" + this.mHeight + " " + this.mConfig + ")";
    }
}
