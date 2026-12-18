package android.text.style;

import android.os.Parcel;
import android.text.ParcelableSpan;
import android.text.TextPaint;

/**
 * AOSP android.text.style.AbsoluteSizeSpan：绝对字号（px 或 dip）。
 */
public class AbsoluteSizeSpan extends MetricAffectingSpan implements ParcelableSpan {

    private final int mSize;
    private final boolean mDip;

    public AbsoluteSizeSpan(int size) {
        this(size, false);
    }

    public AbsoluteSizeSpan(int size, boolean dip) {
        mSize = size;
        mDip = dip;
    }

    public AbsoluteSizeSpan(Parcel src) {
        mSize = src != null ? src.readInt() : 0;
        mDip = src != null && src.readInt() != 0;
    }

    public int getSize() {
        return mSize;
    }

    public boolean getDip() {
        return mDip;
    }

    @Override
    public void updateDrawState(TextPaint ds) {
        apply(ds);
    }

    @Override
    public void updateMeasureState(TextPaint paint) {
        apply(paint);
    }

    private void apply(TextPaint paint) {
        if (paint == null) return;
        float size = mSize;
        if (mDip) size *= paint.density;
        if (size > 0) paint.setTextSize(size);
    }

    @Override
    public int getSpanTypeId() {
        return 16;
    }

    @Override
    public int describeContents() {
        return 0;
    }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        if (dest == null) return;
        dest.writeInt(mSize);
        dest.writeInt(mDip ? 1 : 0);
    }
}
