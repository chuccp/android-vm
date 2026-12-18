package android.text.style;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.os.Parcel;
import android.text.Layout;
import android.text.ParcelableSpan;

/**
 * AOSP android.text.style.BulletSpan：项目符号。
 *
 * <p>VM 排版不逐行绘制符号：度量面（缩进）照常生效，绘制面保留签名。
 */
public class BulletSpan implements LeadingMarginSpan, ParagraphStyle, ParcelableSpan {

    public static final int STANDARD_GAP_WIDTH = 2;
    public static final int STANDARD_BULLET_RADIUS = 4;

    private final int mGapWidth;
    private final int mBulletRadius;
    private final int mColor;
    private final boolean mWantColor;

    public BulletSpan() {
        this(STANDARD_GAP_WIDTH, STANDARD_BULLET_RADIUS, 0, false);
    }

    public BulletSpan(int gapWidth) {
        this(gapWidth, STANDARD_BULLET_RADIUS, 0, false);
    }

    public BulletSpan(int gapWidth, int bulletRadius) {
        this(gapWidth, bulletRadius, 0, false);
    }

    public BulletSpan(int gapWidth, int bulletRadius, int color) {
        this(gapWidth, bulletRadius, color, true);
    }

    private BulletSpan(int gapWidth, int bulletRadius, int color, boolean wantColor) {
        mGapWidth = gapWidth;
        mBulletRadius = bulletRadius;
        mColor = color;
        mWantColor = wantColor;
    }

    public BulletSpan(Parcel src) {
        mGapWidth = src != null ? src.readInt() : STANDARD_GAP_WIDTH;
        mBulletRadius = src != null ? src.readInt() : STANDARD_BULLET_RADIUS;
        mColor = src != null ? src.readInt() : 0;
        mWantColor = src != null && src.readInt() != 0;
    }

    public int getGapWidth() {
        return mGapWidth;
    }

    public int getBulletRadius() {
        return mBulletRadius;
    }

    public int getColor() {
        return mColor;
    }

    @Override
    public int getLeadingMargin(boolean first) {
        return 2 * mBulletRadius + mGapWidth;
    }

    @Override
    public void drawLeadingMargin(Canvas c, Paint p, int x, int dir, int top, int baseline,
                                  int bottom, CharSequence text, int start, int end,
                                  boolean first, Layout layout) {
    }

    @Override
    public int getSpanTypeId() {
        return 8;
    }

    @Override
    public int describeContents() {
        return 0;
    }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        if (dest == null) return;
        dest.writeInt(mGapWidth);
        dest.writeInt(mBulletRadius);
        dest.writeInt(mColor);
        dest.writeInt(mWantColor ? 1 : 0);
    }
}
