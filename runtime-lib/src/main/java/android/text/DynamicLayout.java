package android.text;

/**
 * Guest 侧 android.text.DynamicLayout（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class DynamicLayout extends android.text.Layout {

    public DynamicLayout(java.lang.CharSequence a0, android.text.TextPaint a1, int a2, android.text.Layout.Alignment a3, float a4, float a5, boolean a6) {
        super(a0, a1, a2, a3, a4, a4, a6, (TextUtils$TruncateAt) null, a2);
    }

    public DynamicLayout(java.lang.CharSequence a0, java.lang.CharSequence a1, android.text.TextPaint a2, int a3, android.text.Layout.Alignment a4, float a5, float a6, boolean a7) {
        super(a0, a2, a3, a4, a5, a5, a7, (TextUtils$TruncateAt) null, a3);
    }

    public DynamicLayout(java.lang.CharSequence a0, java.lang.CharSequence a1, android.text.TextPaint a2, int a3, android.text.Layout.Alignment a4, float a5, float a6, boolean a7, android.text.TextUtils$TruncateAt a8, int a9) {
        super(a0, a2, a3, a4, a5, a5, a7, a8, a3);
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

    public boolean getLineContainsTab(int a0) {
        return false;
    }

    public int getParagraphDirection(int a0) {
        return 0;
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

    public int getEllipsizedWidth() {
        return 0;
    }

    public int getEllipsisStart(int a0) {
        return 0;
    }

    public int getEllipsisCount(int a0) {
        return 0;
    }

    public android.graphics.text.LineBreakConfig getLineBreakConfig() {
        return null;
    }

    public final class Builder {

        public Builder() {
        }

        public static android.text.DynamicLayout.Builder obtain(java.lang.CharSequence a0, android.text.TextPaint a1, int a2) {
            return null;
        }

        public android.text.DynamicLayout.Builder setDisplayText(java.lang.CharSequence a0) {
            return null;
        }

        public android.text.DynamicLayout.Builder setAlignment(android.text.Layout.Alignment a0) {
            return null;
        }

        public android.text.DynamicLayout.Builder setTextDirection(android.text.TextDirectionHeuristic a0) {
            return null;
        }

        public android.text.DynamicLayout.Builder setLineSpacing(float a0, float a1) {
            return null;
        }

        public android.text.DynamicLayout.Builder setIncludePad(boolean a0) {
            return null;
        }

        public android.text.DynamicLayout.Builder setUseLineSpacingFromFallbacks(boolean a0) {
            return null;
        }

        public android.text.DynamicLayout.Builder setEllipsizedWidth(int a0) {
            return null;
        }

        public android.text.DynamicLayout.Builder setEllipsize(android.text.TextUtils$TruncateAt a0) {
            return null;
        }

        public android.text.DynamicLayout.Builder setBreakStrategy(int a0) {
            return null;
        }

        public android.text.DynamicLayout.Builder setHyphenationFrequency(int a0) {
            return null;
        }

        public android.text.DynamicLayout.Builder setJustificationMode(int a0) {
            return null;
        }

        public android.text.DynamicLayout.Builder setLineBreakConfig(android.graphics.text.LineBreakConfig a0) {
            return null;
        }

        public android.text.DynamicLayout.Builder setUseBoundsForWidth(boolean a0) {
            return null;
        }

        public android.text.DynamicLayout.Builder setShiftDrawingOffsetForStartOverhang(boolean a0) {
            return null;
        }

        public android.text.DynamicLayout.Builder setMinimumFontMetrics(android.graphics.Paint.FontMetrics a0) {
            return null;
        }

        public android.text.DynamicLayout build() {
            return null;
        }
    }
}
