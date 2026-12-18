package android.text.style;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Rect;
import android.graphics.drawable.Drawable;

/**
 * AOSP android.text.style.DynamicDrawableSpan：内容为 Drawable 的替换 span 基类。
 */
public abstract class DynamicDrawableSpan extends ReplacementSpan {

    public static final int ALIGN_BASELINE = 0;
    public static final int ALIGN_BOTTOM = 1;
    public static final int ALIGN_CENTER = 2;
    public static final int ALIGN_TOP = 3;

    protected final int mVerticalAlignment;

    public DynamicDrawableSpan() {
        this(ALIGN_BOTTOM);
    }

    public DynamicDrawableSpan(int verticalAlignment) {
        mVerticalAlignment = verticalAlignment;
    }

    public abstract Drawable getDrawable();

    @Override
    public int getSize(Paint paint, CharSequence text, int start, int end,
                       Paint.FontMetricsInt fm) {
        Drawable d = getDrawable();
        Rect bounds = new Rect();
        if (d != null) {
            d.getPadding(bounds);
            int width = d.getIntrinsicWidth() + bounds.left + bounds.right;
            int height = d.getIntrinsicHeight() + bounds.top + bounds.bottom;
            if (fm != null) {
                fm.ascent = -height;
                fm.descent = 0;
                fm.top = fm.ascent;
                fm.bottom = 0;
            }
            return width;
        }
        return 0;
    }

    @Override
    public void draw(Canvas canvas, CharSequence text, int start, int end,
                     float x, int top, int y, int bottom, Paint paint) {
        Drawable d = getDrawable();
        if (d == null || canvas == null) return;
        Rect bounds = new Rect();
        d.getPadding(bounds);
        int width = d.getIntrinsicWidth();
        int height = d.getIntrinsicHeight();
        int drawTop;
        switch (mVerticalAlignment) {
            case ALIGN_TOP:
                drawTop = top;
                break;
            case ALIGN_CENTER:
                drawTop = top + ((bottom - top) - height) / 2;
                break;
            case ALIGN_BASELINE:
                drawTop = y - height;
                break;
            default:
                drawTop = bottom - height;
                break;
        }
        canvas.save();
        canvas.translate(x + bounds.left, drawTop + bounds.top);
        d.setBounds(0, 0, width, height);
        d.draw(canvas);
        canvas.restore();
    }
}
