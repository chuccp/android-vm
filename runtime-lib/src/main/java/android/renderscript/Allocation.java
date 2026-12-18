package android.renderscript;

/**
 * Guest 侧 android.renderscript.Allocation（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class Allocation extends android.renderscript.BaseObj {

    public static final int USAGE_GRAPHICS_CONSTANTS = 8;
    public static final int USAGE_GRAPHICS_RENDER_TARGET = 16;
    public static final int USAGE_GRAPHICS_TEXTURE = 2;
    public static final int USAGE_GRAPHICS_VERTEX = 4;
    public static final int USAGE_IO_INPUT = 32;
    public static final int USAGE_IO_OUTPUT = 64;
    public static final int USAGE_SCRIPT = 1;
    public static final int USAGE_SHARED = 128;

    public Allocation() {
    }

    public android.renderscript.Element getElement() {
        return null;
    }

    public int getUsage() {
        return 0;
    }

    public void setAutoPadding(boolean a0) {
    }

    public int getBytesSize() {
        return 0;
    }

    public void finalize() {
    }

    public android.renderscript.Type getType() {
        return null;
    }

    public void syncAll(int a0) {
    }

    public void ioSend() {
    }

    public void ioReceive() {
    }

    public void copyFrom(android.renderscript.BaseObj[] a0) {
    }

    public void copyFromUnchecked(java.lang.Object a0) {
    }

    public void copyFromUnchecked(int[] a0) {
    }

    public void copyFromUnchecked(short[] a0) {
    }

    public void copyFromUnchecked(byte[] a0) {
    }

    public void copyFromUnchecked(float[] a0) {
    }

    public void copyFrom(java.lang.Object a0) {
    }

    public void copyFrom(int[] a0) {
    }

    public void copyFrom(short[] a0) {
    }

    public void copyFrom(byte[] a0) {
    }

    public void copyFrom(float[] a0) {
    }

    public void copyFrom(android.graphics.Bitmap a0) {
    }

    public void copyFrom(android.renderscript.Allocation a0) {
    }

    public void setFromFieldPacker(int a0, android.renderscript.FieldPacker a1) {
    }

    public void setFromFieldPacker(int a0, int a1, android.renderscript.FieldPacker a2) {
    }

    public void setFromFieldPacker(int a0, int a1, int a2, int a3, android.renderscript.FieldPacker a4) {
    }

    public void generateMipmaps() {
    }

    public void copy1DRangeFromUnchecked(int a0, int a1, java.lang.Object a2) {
    }

    public void copy1DRangeFromUnchecked(int a0, int a1, int[] a2) {
    }

    public void copy1DRangeFromUnchecked(int a0, int a1, short[] a2) {
    }

    public void copy1DRangeFromUnchecked(int a0, int a1, byte[] a2) {
    }

    public void copy1DRangeFromUnchecked(int a0, int a1, float[] a2) {
    }

    public void copy1DRangeFrom(int a0, int a1, java.lang.Object a2) {
    }

    public void copy1DRangeFrom(int a0, int a1, int[] a2) {
    }

    public void copy1DRangeFrom(int a0, int a1, short[] a2) {
    }

    public void copy1DRangeFrom(int a0, int a1, byte[] a2) {
    }

    public void copy1DRangeFrom(int a0, int a1, float[] a2) {
    }

    public void copy1DRangeFrom(int a0, int a1, android.renderscript.Allocation a2, int a3) {
    }

    public void copy2DRangeFrom(int a0, int a1, int a2, int a3, java.lang.Object a4) {
    }

    public void copy2DRangeFrom(int a0, int a1, int a2, int a3, byte[] a4) {
    }

    public void copy2DRangeFrom(int a0, int a1, int a2, int a3, short[] a4) {
    }

    public void copy2DRangeFrom(int a0, int a1, int a2, int a3, int[] a4) {
    }

    public void copy2DRangeFrom(int a0, int a1, int a2, int a3, float[] a4) {
    }

    public void copy2DRangeFrom(int a0, int a1, int a2, int a3, android.renderscript.Allocation a4, int a5, int a6) {
    }

    public void copy2DRangeFrom(int a0, int a1, android.graphics.Bitmap a2) {
    }

    public void copy3DRangeFrom(int a0, int a1, int a2, int a3, int a4, int a5, java.lang.Object a6) {
    }

    public void copy3DRangeFrom(int a0, int a1, int a2, int a3, int a4, int a5, android.renderscript.Allocation a6, int a7, int a8, int a9) {
    }

    public void copyTo(android.graphics.Bitmap a0) {
    }

    public void copyTo(java.lang.Object a0) {
    }

    public void copyTo(byte[] a0) {
    }

    public void copyTo(short[] a0) {
    }

    public void copyTo(int[] a0) {
    }

    public void copyTo(float[] a0) {
    }

    public void resize(int a0) {
    }

    public void copy1DRangeToUnchecked(int a0, int a1, java.lang.Object a2) {
    }

    public void copy1DRangeToUnchecked(int a0, int a1, int[] a2) {
    }

    public void copy1DRangeToUnchecked(int a0, int a1, short[] a2) {
    }

    public void copy1DRangeToUnchecked(int a0, int a1, byte[] a2) {
    }

    public void copy1DRangeToUnchecked(int a0, int a1, float[] a2) {
    }

    public void copy1DRangeTo(int a0, int a1, java.lang.Object a2) {
    }

    public void copy1DRangeTo(int a0, int a1, int[] a2) {
    }

    public void copy1DRangeTo(int a0, int a1, short[] a2) {
    }

    public void copy1DRangeTo(int a0, int a1, byte[] a2) {
    }

    public void copy1DRangeTo(int a0, int a1, float[] a2) {
    }

    public void copy2DRangeTo(int a0, int a1, int a2, int a3, java.lang.Object a4) {
    }

    public void copy2DRangeTo(int a0, int a1, int a2, int a3, byte[] a4) {
    }

    public void copy2DRangeTo(int a0, int a1, int a2, int a3, short[] a4) {
    }

    public void copy2DRangeTo(int a0, int a1, int a2, int a3, int[] a4) {
    }

    public void copy2DRangeTo(int a0, int a1, int a2, int a3, float[] a4) {
    }

    public void copy3DRangeTo(int a0, int a1, int a2, int a3, int a4, int a5, java.lang.Object a6) {
    }

    public static android.renderscript.Allocation createTyped(android.renderscript.RenderScript a0, android.renderscript.Type a1, android.renderscript.Allocation.MipmapControl a2, int a3) {
        return null;
    }

    public static android.renderscript.Allocation createTyped(android.renderscript.RenderScript a0, android.renderscript.Type a1, int a2) {
        return null;
    }

    public static android.renderscript.Allocation createTyped(android.renderscript.RenderScript a0, android.renderscript.Type a1) {
        return null;
    }

    public static android.renderscript.Allocation createSized(android.renderscript.RenderScript a0, android.renderscript.Element a1, int a2, int a3) {
        return null;
    }

    public static android.renderscript.Allocation createSized(android.renderscript.RenderScript a0, android.renderscript.Element a1, int a2) {
        return null;
    }

    public static android.renderscript.Allocation createFromBitmap(android.renderscript.RenderScript a0, android.graphics.Bitmap a1, android.renderscript.Allocation.MipmapControl a2, int a3) {
        return null;
    }

    public java.nio.ByteBuffer getByteBuffer() {
        return null;
    }

    public static android.renderscript.Allocation[] createAllocations(android.renderscript.RenderScript a0, android.renderscript.Type a1, int a2, int a3) {
        return null;
    }

    public long getStride() {
        return 0L;
    }

    public long getTimeStamp() {
        return 0L;
    }

    public android.view.Surface getSurface() {
        return null;
    }

    public void setSurface(android.view.Surface a0) {
    }

    public static android.renderscript.Allocation createFromBitmap(android.renderscript.RenderScript a0, android.graphics.Bitmap a1) {
        return null;
    }

    public static android.renderscript.Allocation createCubemapFromBitmap(android.renderscript.RenderScript a0, android.graphics.Bitmap a1, android.renderscript.Allocation.MipmapControl a2, int a3) {
        return null;
    }

    public static android.renderscript.Allocation createCubemapFromBitmap(android.renderscript.RenderScript a0, android.graphics.Bitmap a1) {
        return null;
    }

    public static android.renderscript.Allocation createCubemapFromCubeFaces(android.renderscript.RenderScript a0, android.graphics.Bitmap a1, android.graphics.Bitmap a2, android.graphics.Bitmap a3, android.graphics.Bitmap a4, android.graphics.Bitmap a5, android.graphics.Bitmap a6, android.renderscript.Allocation.MipmapControl a7, int a8) {
        return null;
    }

    public static android.renderscript.Allocation createCubemapFromCubeFaces(android.renderscript.RenderScript a0, android.graphics.Bitmap a1, android.graphics.Bitmap a2, android.graphics.Bitmap a3, android.graphics.Bitmap a4, android.graphics.Bitmap a5, android.graphics.Bitmap a6) {
        return null;
    }

    public static android.renderscript.Allocation createFromBitmapResource(android.renderscript.RenderScript a0, android.content.res.Resources a1, int a2, android.renderscript.Allocation.MipmapControl a3, int a4) {
        return null;
    }

    public static android.renderscript.Allocation createFromBitmapResource(android.renderscript.RenderScript a0, android.content.res.Resources a1, int a2) {
        return null;
    }

    public static android.renderscript.Allocation createFromString(android.renderscript.RenderScript a0, java.lang.String a1, int a2) {
        return null;
    }

    public void setOnBufferAvailableListener(android.renderscript.Allocation.OnBufferAvailableListener a0) {
    }

    public void destroy() {
    }

    public enum MipmapControl {

        MIPMAP_NONE, MIPMAP_FULL, MIPMAP_ON_SYNC_TO_TEXTURE;
    }

    public interface OnBufferAvailableListener {

        default void onBufferAvailable(android.renderscript.Allocation a0) {
        }
    }
}
