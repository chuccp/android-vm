package android.text.style;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.text.Layout;

/**
 * AOSP android.text.style.LeadingMarginSpan：段落缩进。
 *
 * <p>VM 的文本排版按整段处理：度量面（getLeadingMargin）照常生效，绘制面保留
 * AOSP 签名与默认实现（Standard 不画装饰线）。
 */
public interface LeadingMarginSpan extends ParagraphStyle {

    int getLeadingMargin(boolean first);

    void drawLeadingMargin(Canvas c, Paint p, int x, int dir, int top, int baseline,
                           int bottom, CharSequence text, int start, int end,
                           boolean first, Layout layout);

    /** AOSP LeadingMarginSpan.Standard。 */
    class Standard implements LeadingMarginSpan {

        private final int mFirst;
        private final int mRest;

        public Standard(int leadingMargin) {
            this(leadingMargin, leadingMargin);
        }

        public Standard(int first, int rest) {
            mFirst = first;
            mRest = rest;
        }

        @Override
        public int getLeadingMargin(boolean first) {
            return first ? mFirst : mRest;
        }

        @Override
        public void drawLeadingMargin(Canvas c, Paint p, int x, int dir, int top, int baseline,
                                      int bottom, CharSequence text, int start, int end,
                                      boolean first, Layout layout) {
        }
    }
}
