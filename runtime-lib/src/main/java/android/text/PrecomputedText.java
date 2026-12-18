package android.text;

/**
 * Guest 侧 android.text.PrecomputedText（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class PrecomputedText implements android.text.Spannable {

    public PrecomputedText() {
    }

    public static android.text.PrecomputedText create(java.lang.CharSequence a0, android.text.PrecomputedText.Params a1) {
        return null;
    }

    public android.text.PrecomputedText.Params getParams() {
        return null;
    }

    public int getParagraphCount() {
        return 0;
    }

    public int getParagraphStart(int a0) {
        return 0;
    }

    public int getParagraphEnd(int a0) {
        return 0;
    }

    public float getWidth(int a0, int a1) {
        return 0.0f;
    }

    public void getBounds(int a0, int a1, android.graphics.Rect a2) {
    }

    public void getFontMetricsInt(int a0, int a1, android.graphics.Paint.FontMetricsInt a2) {
    }

    public void setSpan(java.lang.Object a0, int a1, int a2, int a3) {
    }

    public void removeSpan(java.lang.Object a0) {
    }

    public java.lang.Object[] getSpans(int a0, int a1, java.lang.Class a2) {
        return null;
    }

    public int getSpanStart(java.lang.Object a0) {
        return 0;
    }

    public int getSpanEnd(java.lang.Object a0) {
        return 0;
    }

    public int getSpanFlags(java.lang.Object a0) {
        return 0;
    }

    public int nextSpanTransition(int a0, int a1, java.lang.Class a2) {
        return 0;
    }

    public int length() {
        return 0;
    }

    public char charAt(int a0) {
        return (char) 0;
    }

    public java.lang.CharSequence subSequence(int a0, int a1) {
        return null;
    }

    public java.lang.String toString() {
        return null;
    }

    public final class Params {

        public Params() {
        }

        public android.text.TextPaint getTextPaint() {
            return null;
        }

        public android.text.TextDirectionHeuristic getTextDirection() {
            return null;
        }

        public int getBreakStrategy() {
            return 0;
        }

        public int getHyphenationFrequency() {
            return 0;
        }

        public android.graphics.text.LineBreakConfig getLineBreakConfig() {
            return null;
        }

        public boolean equals(java.lang.Object a0) {
            return false;
        }

        public int hashCode() {
            return 0;
        }

        public java.lang.String toString() {
            return null;
        }

        public class Builder {

            public Builder() {
            }

            public Builder(android.text.TextPaint a0) {
            }

            public Builder(android.text.PrecomputedText.Params a0) {
            }

            public android.text.PrecomputedText.Params.Builder setBreakStrategy(int a0) {
                return null;
            }

            public android.text.PrecomputedText.Params.Builder setHyphenationFrequency(int a0) {
                return null;
            }

            public android.text.PrecomputedText.Params.Builder setTextDirection(android.text.TextDirectionHeuristic a0) {
                return null;
            }

            public android.text.PrecomputedText.Params.Builder setLineBreakConfig(android.graphics.text.LineBreakConfig a0) {
                return null;
            }

            public android.text.PrecomputedText.Params build() {
                return null;
            }
        }
    }
}
