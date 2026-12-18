package android.text.style;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.text.Layout;

/**
 * AOSP android.text.style.LineBackgroundSpan：整行背景装饰。
 */
public interface LineBackgroundSpan extends ParagraphStyle {

    void drawBackground(Canvas c, Paint p, CharSequence text, int start, int end,
                        int ltop, int baseline, int btop, int rbottom, int lbottom,
                        Layout layout);
}
