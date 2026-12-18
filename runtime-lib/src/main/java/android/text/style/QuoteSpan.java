package android.text.style;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.os.Parcel;
import android.text.Layout;
import android.text.ParcelableSpan;

/**
 * AOSP android.text.style.QuoteSpan：引用块（左侧竖条）。
 *
 * <p>VM 排版不逐行绘制装饰：度量面（缩进）照常生效，绘制面保留签名。
 */
public class QuoteSpan implements LeadingMarginSpan, LineBackgroundSpan, ParcelableSpan {

    public static final int STANDARD_COLOR = 0xff0000ff;
    public static final int STANDARD_GAP_WIDTH = 2;
    public static final int STANDARD_STRIPE_WIDTH = 2;

    private final int mColor;
    private final int mStripeWidth;
    private final int mGapWidth;

    public QuoteSpan() {
        this(STANDARD_COLOR, STANDARD_STRIPE_WIDTH, STANDARD_GAP_WIDTH);
    }

    public QuoteSpan(int color) {
        this(color, STANDARD_STRIPE_WIDTH, STANDARD_GAP_WIDTH);
    }

    public QuoteSpan(int color, int stripeWidth, int gapWidth) {
        mColor = color;
        mStripeWidth = stripeWidth;
        mGapWidth = gapWidth;
    }

    public QuoteSpan(Parcel src) {
        mColor = src != null ? src.readInt() : STANDARD_COLOR;
        mStripeWidth = src != null ? src.readInt() : STANDARD_STRIPE_WIDTH;
        mGapWidth = src != null ? src.readInt() : STANDARD_GAP_WIDTH;
    }

    public int getColor() {
        return mColor;
    }

    public int getStripeWidth() {
        return mStripeWidth;
    }

    public int getGapWidth() {
        return mGapWidth;
    }

    @Override
    public int getLeadingMargin(boolean first) {
        return mStripeWidth + mGapWidth;
    }

    @Override
    public void drawLeadingMargin(Canvas c, Paint p, int x, int dir, int top, int baseline,
                                  int bottom, CharSequence text, int start, int end,
                                  boolean first, Layout layout) {
    }

    @Override
    public void drawBackground(Canvas c, Paint p, CharSequence text, int start, int end,
                               int ltop, int baseline, int btop, int rbottom, int lbottom,
                               Layout layout) {
    }

    @Override
    public int getSpanTypeId() {
        return 9;
    }

    @Override
    public int describeContents() {
        return 0;
    }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        if (dest == null) return;
        dest.writeInt(mColor);
        dest.writeInt(mStripeWidth);
        dest.writeInt(mGapWidth);
    }
}
