package android.graphics;

/**
 * Guest 侧 android.graphics.RecordingCanvas（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class RecordingCanvas extends android.graphics.Canvas {

    public RecordingCanvas() {
    }

    public void setDensity(int a0) {
    }

    public boolean isHardwareAccelerated() {
        return false;
    }

    public void setBitmap(android.graphics.Bitmap a0) {
    }

    public boolean isOpaque() {
        return false;
    }

    public int getWidth() {
        return 0;
    }

    public int getHeight() {
        return 0;
    }

    public int getMaximumBitmapWidth() {
        return 0;
    }

    public int getMaximumBitmapHeight() {
        return 0;
    }

    public void enableZ() {
    }

    public void disableZ() {
    }

    public void drawRenderNode(android.graphics.RenderNode a0) {
    }

    public void drawTextOnPath(char[] a0, int a1, int a2, android.graphics.Path a3, float a4, float a5, android.graphics.Paint a6) {
    }

    public void drawTextOnPath(java.lang.String a0, android.graphics.Path a1, float a2, float a3, android.graphics.Paint a4) {
    }

    public void drawPosText(char[] a0, int a1, int a2, float[] a3, android.graphics.Paint a4) {
    }

    public void drawPosText(java.lang.String a0, float[] a1, android.graphics.Paint a2) {
    }

    public void drawOval(float a0, float a1, float a2, float a3, android.graphics.Paint a4) {
    }

    public void drawOval(android.graphics.RectF a0, android.graphics.Paint a1) {
    }

    public void drawDoubleRoundRect(android.graphics.RectF a0, float a1, float a2, android.graphics.RectF a3, float a4, float a5, android.graphics.Paint a6) {
    }

    public void drawDoubleRoundRect(android.graphics.RectF a0, float[] a1, android.graphics.RectF a2, float[] a3, android.graphics.Paint a4) {
    }

    public void drawPoint(float a0, float a1, android.graphics.Paint a2) {
    }

    public void drawPatch(android.graphics.NinePatch a0, android.graphics.Rect a1, android.graphics.Paint a2) {
    }

    public void drawPatch(android.graphics.NinePatch a0, android.graphics.RectF a1, android.graphics.Paint a2) {
    }

    public void drawBitmap(android.graphics.Bitmap a0, float a1, float a2, android.graphics.Paint a3) {
    }

    public void drawBitmap(android.graphics.Bitmap a0, android.graphics.Matrix a1, android.graphics.Paint a2) {
    }

    public void drawBitmap(android.graphics.Bitmap a0, android.graphics.Rect a1, android.graphics.Rect a2, android.graphics.Paint a3) {
    }

    public void drawBitmap(android.graphics.Bitmap a0, android.graphics.Rect a1, android.graphics.RectF a2, android.graphics.Paint a3) {
    }

    public void drawBitmap(int[] a0, int a1, int a2, float a3, float a4, int a5, int a6, boolean a7, android.graphics.Paint a8) {
    }

    public void drawBitmap(int[] a0, int a1, int a2, int a3, int a4, int a5, int a6, boolean a7, android.graphics.Paint a8) {
    }

    public void drawColor(int a0) {
    }

    public void drawColor(int a0, android.graphics.PorterDuff.Mode a1) {
    }

    public void drawColor(int a0, android.graphics.BlendMode a1) {
    }

    public void drawColor(long a0, android.graphics.BlendMode a1) {
    }

    public void drawPoints(float[] a0, int a1, int a2, android.graphics.Paint a3) {
    }

    public void drawPoints(float[] a0, android.graphics.Paint a1) {
    }

    public void drawRoundRect(float a0, float a1, float a2, float a3, float a4, float a5, android.graphics.Paint a6) {
    }

    public void drawRoundRect(android.graphics.RectF a0, float a1, float a2, android.graphics.Paint a3) {
    }

    public void drawPaint(android.graphics.Paint a0) {
    }

    public void drawBitmapMesh(android.graphics.Bitmap a0, int a1, int a2, float[] a3, int a4, int[] a5, int a6, android.graphics.Paint a7) {
    }

    public void drawTextRun(char[] a0, int a1, int a2, int a3, int a4, float a5, float a6, boolean a7, android.graphics.Paint a8) {
    }

    public void drawTextRun(java.lang.CharSequence a0, int a1, int a2, int a3, int a4, float a5, float a6, boolean a7, android.graphics.Paint a8) {
    }

    public void drawTextRun(android.graphics.text.MeasuredText a0, int a1, int a2, int a3, int a4, float a5, float a6, boolean a7, android.graphics.Paint a8) {
    }

    public void drawMesh(android.graphics.Mesh a0, android.graphics.BlendMode a1, android.graphics.Paint a2) {
    }

    public void drawCircle(float a0, float a1, float a2, android.graphics.Paint a3) {
    }

    public void drawText(char[] a0, int a1, int a2, float a3, float a4, android.graphics.Paint a5) {
    }

    public void drawText(java.lang.CharSequence a0, int a1, int a2, float a3, float a4, android.graphics.Paint a5) {
    }

    public void drawText(java.lang.String a0, float a1, float a2, android.graphics.Paint a3) {
    }

    public void drawText(java.lang.String a0, int a1, int a2, float a3, float a4, android.graphics.Paint a5) {
    }

    public void drawArc(float a0, float a1, float a2, float a3, float a4, float a5, boolean a6, android.graphics.Paint a7) {
    }

    public void drawArc(android.graphics.RectF a0, float a1, float a2, boolean a3, android.graphics.Paint a4) {
    }

    public void drawLine(float a0, float a1, float a2, float a3, android.graphics.Paint a4) {
    }

    public void drawVertices(android.graphics.Canvas.VertexMode a0, int a1, float[] a2, int a3, float[] a4, int a5, int[] a6, int a7, short[] a8, int a9, int a10, android.graphics.Paint a11) {
    }

    public void drawRGB(int a0, int a1, int a2) {
    }

    public void drawLines(float[] a0, int a1, int a2, android.graphics.Paint a3) {
    }

    public void drawLines(float[] a0, android.graphics.Paint a1) {
    }

    public void drawRegion(android.graphics.Region a0, android.graphics.Paint a1) {
    }

    public void drawPicture(android.graphics.Picture a0) {
    }

    public void drawPicture(android.graphics.Picture a0, android.graphics.Rect a1) {
    }

    public void drawPicture(android.graphics.Picture a0, android.graphics.RectF a1) {
    }

    public void drawGlyphs(int[] a0, int a1, float[] a2, int a3, int a4, android.graphics.fonts.Font a5, android.graphics.Paint a6) {
    }

    public void drawARGB(int a0, int a1, int a2, int a3) {
    }

    public void drawPath(android.graphics.Path a0, android.graphics.Paint a1) {
    }

    public void drawRect(float a0, float a1, float a2, float a3, android.graphics.Paint a4) {
    }

    public void drawRect(android.graphics.Rect a0, android.graphics.Paint a1) {
    }

    public void drawRect(android.graphics.RectF a0, android.graphics.Paint a1) {
    }
}
