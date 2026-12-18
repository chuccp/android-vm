package android.text.style;

import android.graphics.Paint;
import android.text.TextPaint;

/**
 * AOSP android.text.style.LineHeightSpan：行高 span。
 */
public interface LineHeightSpan extends ParagraphStyle {

    void chooseHeight(CharSequence text, int start, int end, int spanstartv, int lineHeight,
                      Paint.FontMetricsInt fm);

    /** AOSP LineHeightSpan.WithDensity：带 density 的行高回调。 */
    interface WithDensity extends LineHeightSpan {
        void chooseHeight(CharSequence text, int start, int end, int spanstartv, int lineHeight,
                          Paint.FontMetricsInt fm, TextPaint paint);
    }

    /** AOSP LineHeightSpan.Standard：把行高固定为指定像素。 */
    class Standard implements LineHeightSpan, WithDensity {

        private final int mHeight;

        public Standard(int height) {
            mHeight = height;
        }

        @Override
        public void chooseHeight(CharSequence text, int start, int end, int spanstartv,
                                 int lineHeight, Paint.FontMetricsInt fm) {
            apply(fm, 1.0f);
        }

        @Override
        public void chooseHeight(CharSequence text, int start, int end, int spanstartv,
                                 int lineHeight, Paint.FontMetricsInt fm, TextPaint paint) {
            apply(fm, paint != null ? paint.density : 1.0f);
        }

        private void apply(Paint.FontMetricsInt fm, float density) {
            if (fm == null) return;
            int height = (int) (mHeight * density);
            if (height <= 0) return;
            int ascent = fm.ascent;
            int descent = fm.descent;
            int current = descent - ascent;
            if (current <= 0) return;
            fm.ascent -= (height - current) / 2;
            fm.descent += (height - current) - (height - current) / 2;
        }
    }
}
