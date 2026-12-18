package android.text;

/**
 * Guest 侧 android.text.BoringLayout（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class BoringLayout extends android.text.Layout implements android.text.TextUtils$EllipsizeCallback {

    public BoringLayout(java.lang.CharSequence a0, android.text.TextPaint a1, int a2, android.text.Layout.Alignment a3, float a4, float a5, android.text.BoringLayout.Metrics a6, boolean a7) {
        super(a0, a1, a2, a3, a4, a4, a7, (TextUtils$TruncateAt) null, a2);
    }

    public BoringLayout(java.lang.CharSequence a0, android.text.TextPaint a1, int a2, android.text.Layout.Alignment a3, float a4, float a5, android.text.BoringLayout.Metrics a6, boolean a7, android.text.TextUtils$TruncateAt a8, int a9) {
        super(a0, a1, a2, a3, a4, a4, a7, a8, a2);
    }

    public BoringLayout(java.lang.CharSequence a0, android.text.TextPaint a1, int a2, android.text.Layout.Alignment a3, float a4, float a5, android.text.BoringLayout.Metrics a6, boolean a7, android.text.TextUtils$TruncateAt a8, int a9, boolean a10) {
        super(a0, a1, a2, a3, a4, a4, a7, a8, a2);
    }

    public static android.text.BoringLayout make(java.lang.CharSequence a0, android.text.TextPaint a1, int a2, android.text.Layout.Alignment a3, float a4, float a5, android.text.BoringLayout.Metrics a6, boolean a7) {
        return null;
    }

    public static android.text.BoringLayout make(java.lang.CharSequence a0, android.text.TextPaint a1, int a2, android.text.Layout.Alignment a3, float a4, float a5, android.text.BoringLayout.Metrics a6, boolean a7, android.text.TextUtils$TruncateAt a8, int a9) {
        return null;
    }

    public static android.text.BoringLayout make(java.lang.CharSequence a0, android.text.TextPaint a1, int a2, android.text.Layout.Alignment a3, android.text.BoringLayout.Metrics a4, boolean a5, android.text.TextUtils$TruncateAt a6, int a7, boolean a8) {
        return null;
    }

    public android.text.BoringLayout replaceOrMake(java.lang.CharSequence a0, android.text.TextPaint a1, int a2, android.text.Layout.Alignment a3, float a4, float a5, android.text.BoringLayout.Metrics a6, boolean a7) {
        return null;
    }

    public android.text.BoringLayout replaceOrMake(java.lang.CharSequence a0, android.text.TextPaint a1, int a2, android.text.Layout.Alignment a3, android.text.BoringLayout.Metrics a4, boolean a5, android.text.TextUtils$TruncateAt a6, int a7, boolean a8) {
        return null;
    }

    public android.text.BoringLayout replaceOrMake(java.lang.CharSequence a0, android.text.TextPaint a1, int a2, android.text.Layout.Alignment a3, float a4, float a5, android.text.BoringLayout.Metrics a6, boolean a7, android.text.TextUtils$TruncateAt a8, int a9) {
        return null;
    }

    public static android.text.BoringLayout.Metrics isBoring(java.lang.CharSequence a0, android.text.TextPaint a1) {
        return null;
    }

    public static android.text.BoringLayout.Metrics isBoring(java.lang.CharSequence a0, android.text.TextPaint a1, android.text.BoringLayout.Metrics a2) {
        return null;
    }

    public static android.text.BoringLayout.Metrics isBoring(java.lang.CharSequence a0, android.text.TextPaint a1, android.text.TextDirectionHeuristic a2, boolean a3, android.text.BoringLayout.Metrics a4) {
        return null;
    }

    public int getHeight() {
        return 0;
    }

    public int getLineCount() {
        return 0;
    }

    public int getLineTop(int a0) {
        return 0;
    }

    public int getLineDescent(int a0) {
        return 0;
    }

    public int getLineStart(int a0) {
        return 0;
    }

    public int getParagraphDirection(int a0) {
        return 0;
    }

    public boolean getLineContainsTab(int a0) {
        return false;
    }

    public float getLineMax(int a0) {
        return 0.0f;
    }

    public float getLineWidth(int a0) {
        return 0.0f;
    }

    public android.text.Layout.Directions getLineDirections(int a0) {
        return null;
    }

    public int getTopPadding() {
        return 0;
    }

    public int getBottomPadding() {
        return 0;
    }

    public int getEllipsisCount(int a0) {
        return 0;
    }

    public int getEllipsisStart(int a0) {
        return 0;
    }

    public int getEllipsizedWidth() {
        return 0;
    }

    public boolean isFallbackLineSpacingEnabled() {
        return false;
    }

    public android.graphics.RectF computeDrawingBoundingBox() {
        return null;
    }

    public void draw(android.graphics.Canvas a0, android.graphics.Path a1, android.graphics.Paint a2, int a3) {
    }

    public void ellipsized(int a0, int a1) {
    }

    public class Metrics extends android.graphics.Paint.FontMetricsInt {

        public int width = 0;

        public Metrics() {
        }

        public android.graphics.RectF getDrawingBoundingBox() {
            return null;
        }

        public java.lang.String toString() {
            return null;
        }
    }
}
