package android.graphics;

/**
 * Guest 侧 android.graphics.Canvas（lib owner，C11）。
 *
 * <p>语义与状态归 VM：每个实例持有一个 VM 侧原生画布句柄（{@code mNativePtr}），
 * 公开方法声明为 {@code native}，由 C++ 侧把既有实现绑上来（HOST 后端执行光栅/
 * GPU 提交）。宿主不再创建 {@code Canvas} 类（原 {@code MakeCanvasClass} 已删除），
 * 也不再存在同 descriptor 双 owner。
 *
 * <p>反射出来的宿主 View 仍然照常工作；guest 代码（androidx、应用 onDraw）拿到的
 * Canvas 是本类实例，绘制指令经 {@code VmCanvas} 落到宿主 Canvas。
 */
public class Canvas {
    /**
     * AOSP Canvas.isHardwareAccelerated：窗口画布由宿主 HWUI/Skia 轨合成返回
     * true；Canvas(Bitmap)/setBitmap(Bitmap) 建立的离屏像素画布属于软件画布，
     * 按 AOSP 语义返回 false（依赖该判断选择录制/直接光栅化路径的库据此走软件轨）。
     */
    /** AOSP Canvas.enableZ()：软件画布不维护显示列表层级，空操作即可。 */
    public void enableZ() {
    }

    /** AOSP Canvas.disableZ()：与 enableZ 配对，软件画布空操作。 */
    public void disableZ() {
    }

    public boolean isHardwareAccelerated() {
        return !nativeIsBitmap();
    }

    /** 当前画布是否绑定到离屏位图像素面（软件画布）。 */
    private native boolean nativeIsBitmap();

    /** VM 侧原生画布句柄（C++ Canvas*）。 */
    private long mNativePtr;

    public Canvas() {
        nativeInitEmpty();
    }

    public Canvas(Bitmap bitmap) {
        nativeInitBitmap(bitmap);
    }

    private native void nativeInitEmpty();

    private native void nativeInitBitmap(Bitmap bitmap);

    public native void translate(float dx, float dy);

    public native void rotate(float degrees);

    public native void rotate(float degrees, float px, float py);

    public native void scale(float sx, float sy);

    public native void scale(float sx, float sy, float px, float py);

    public native void skew(float sx, float sy);

    public native void concat(Matrix matrix);

    public native void getMatrix(Matrix matrix);

    public native void setMatrix(Matrix matrix);

    public native int save();

    public native int saveLayer(float left, float top, float right, float bottom, Paint paint);
    public native int saveLayer(float left, float top, float right, float bottom, Paint paint,
                                int saveFlags);
    public native int saveLayer(RectF bounds, Paint paint);

    public native int saveLayer(RectF bounds, Paint paint, int saveFlags);

    public native int saveLayerAlpha(float left, float top, float right, float bottom, int alpha,
                                     int flags);

    public native int saveLayerAlpha(float left, float top, float right, float bottom, int alpha);

    public native int saveLayerAlpha(RectF bounds, int alpha, int flags);

    public native int saveLayerAlpha(RectF bounds, int alpha);

    public native void restore();

    public native void restoreToCount(int saveCount);

    /** AOSP Canvas：设置/读取绘制过滤器（VM 绘制管线暂无 DrawFilter 后端，保留状态面）。 */
    public DrawFilter getDrawFilter() {
        return null;
    }

    public void setDrawFilter(DrawFilter filter) {
    }

    public native boolean clipRect(float left, float top, float right, float bottom);

    public native boolean clipRect(int left, int top, int right, int bottom);

    public native boolean clipRect(Rect rect);

    public native boolean clipRect(RectF rect);

    private native boolean nativeClipRectOp(float left, float top, float right,
                                            float bottom, int op);

    public boolean clipRect(Rect rect, Region.Op op) {
        if (rect == null) return false;
        return nativeClipRectOp(rect.left, rect.top, rect.right, rect.bottom,
                op != null ? op.ordinal() : Region.Op.INTERSECT.ordinal());
    }

    public boolean clipRect(float left, float top, float right, float bottom, Region.Op op) {
        return nativeClipRectOp(left, top, right, bottom,
                op != null ? op.ordinal() : Region.Op.INTERSECT.ordinal());
    }

    public boolean clipRect(int left, int top, int right, int bottom, Region.Op op) {
        return nativeClipRectOp(left, top, right, bottom,
                op != null ? op.ordinal() : Region.Op.INTERSECT.ordinal());
    }

    public boolean clipRect(RectF rect, Region.Op op) {
        if (rect == null) return false;
        return nativeClipRectOp(rect.left, rect.top, rect.right, rect.bottom,
                op != null ? op.ordinal() : Region.Op.INTERSECT.ordinal());
    }

    public native boolean clipPath(Path path);

    public boolean clipPath(Path path, Region.Op op) {
        return clipPath(path);
    }

    public native void drawText(String text, float x, float y, Paint paint);

    public native void drawText(String text, int start, int end, float x, float y, Paint paint);

    public native void drawText(char[] text, int index, int count, float x, float y, Paint paint);

    public native void drawText(CharSequence text, int start, int end, float x, float y,
                                Paint paint);

    public native void drawTextRun(CharSequence text, int start, int end, int contextStart,
                                   int contextEnd, float x, float y, boolean isRtl, Paint paint);

    public native void drawTextRun(char[] text, int index, int count, int contextIndex,
                                   int contextCount, float x, float y, boolean isRtl, Paint paint);

    public native void drawLine(float startX, float startY, float stopX, float stopY, Paint paint);

    public native void drawLines(float[] pts, Paint paint);

    public native void drawRect(float left, float top, float right, float bottom, Paint paint);

    public native void drawRect(Rect rect, Paint paint);

    public native void drawRect(RectF rect, Paint paint);

    public native void drawCircle(float cx, float cy, float radius, Paint paint);

    /** AOSP Canvas.drawArc(RectF, startAngle, sweepAngle, useCenter, Paint)。 */
    public native void drawArc(RectF oval, float startAngle, float sweepAngle,
                               boolean useCenter, Paint paint);

    /** AOSP Canvas.drawArc(float,float,float,float,float,float,boolean,Paint)。 */
    public native void drawArc(float left, float top, float right, float bottom,
                               float startAngle, float sweepAngle, boolean useCenter,
                               Paint paint);

    /** AOSP drawPoint：按 paint 的 strokeWidth/cap 画点；投影面用圆点等价绘制。 */
    public void drawPoint(float x, float y, Paint paint) {
        if (paint == null) return;
        float r = paint.getStrokeWidth() * 0.5f;
        if (r <= 0f) r = 0.5f;
        drawCircle(x, y, r, paint);
    }

    public void drawPoints(float[] pts, int offset, int count, Paint paint) {
        if (pts == null || paint == null || count <= 0) return;
        int end = Math.min(pts.length, offset + count * 2);
        for (int i = offset; i + 1 < end; i += 2) {
            drawPoint(pts[i], pts[i + 1], paint);
        }
    }

    public void drawPoints(float[] pts, Paint paint) {
        if (pts == null) return;
        drawPoints(pts, 0, pts.length / 2, paint);
    }

    /** AOSP Canvas.drawOval：等价于圆角半径为半宽/半高的圆角矩形绘制。 */
    public void drawOval(RectF oval, Paint paint) {
        if (oval == null) throw new NullPointerException("oval == null");
        float rx = (oval.right - oval.left) * 0.5f;
        float ry = (oval.bottom - oval.top) * 0.5f;
        drawRoundRect(oval, rx, ry, paint);
    }

    public void drawOval(Rect rect, Paint paint) {
        if (rect == null) throw new NullPointerException("rect == null");
        drawOval(new RectF(rect), paint);
    }

    public void drawOval(float left, float top, float right, float bottom, Paint paint) {
        drawOval(new RectF(left, top, right, bottom), paint);
    }

    public native void drawRoundRect(float left, float top, float right, float bottom,
                                     float rx, float ry, Paint paint);

    public native void drawRoundRect(RectF rect, float rx, float ry, Paint paint);

    public native void drawPath(Path path, Paint paint);

    public native void drawBitmap(Bitmap bitmap, float left, float top, Paint paint);

    public native void drawBitmap(Bitmap bitmap, Matrix matrix, Paint paint);

    public native void drawBitmap(Bitmap bitmap, Rect src, Rect dst, Paint paint);

    public native void drawBitmap(Bitmap bitmap, Rect src, RectF dst, Paint paint);

    public native void drawRGB(int r, int g, int b);

    /** AOSP Canvas.drawARGB：等价于 drawColor(argb)，透明/半透明时按裁剪区填充。 */
    public void drawARGB(int a, int r, int g, int b) {
        if (a <= 0) return;
        if (a >= 255) {
            drawRGB(r, g, b);
            return;
        }
        Paint paint = new Paint();
        paint.setColor((a << 24) | ((r & 0xff) << 16) | ((g & 0xff) << 8) | (b & 0xff));
        Rect clip = getClipBounds();
        if (clip != null && !clip.isEmpty()) {
            drawRect(clip, paint);
        }
    }

    /** AOSP Canvas.drawColor(int)。 */
    public void drawColor(int color) {
        drawARGB((color >>> 24) & 0xff, (color >>> 16) & 0xff,
                (color >>> 8) & 0xff, color & 0xff);
    }

    /** AOSP Canvas.drawColor(int, PorterDuff.Mode)。 */
    public void drawColor(int color, PorterDuff.Mode mode) {
        if (mode == null || mode == PorterDuff.Mode.SRC_OVER) {
            drawColor(color);
            return;
        }
        Paint paint = new Paint();
        paint.setColor(color);
        paint.setXfermode(new PorterDuffXfermode(mode));
        Rect clip = getClipBounds();
        if (clip != null && !clip.isEmpty()) {
            drawRect(clip, paint);
        } else {
            drawRect(0, 0, getWidth(), getHeight(), paint);
        }
    }

    public native int getWidth();

    public native int getHeight();

    public native boolean getClipBounds(Rect bounds);

    public Rect getClipBounds() {
        Rect r = new Rect();
        if (!getClipBounds(r)) return null;
        return r;
    }

    public native void setBitmap(Bitmap bitmap);

    /** 将 RenderNode 录制的显示列表按节点属性回放到当前画布命令流。 */
    public native void drawRenderNode(RenderNode node);

    public enum VertexMode {
        TRIANGLES, TRIANGLE_STRIP, TRIANGLE_FAN
    }
}
