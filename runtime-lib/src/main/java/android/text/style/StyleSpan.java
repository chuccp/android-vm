package android.text.style;

import android.graphics.Typeface;
import android.os.Parcel;
import android.text.ParcelableSpan;
import android.text.TextPaint;

/**
 * AOSP android.text.style.StyleSpan：区间粗体/斜体。
 *
 * <p>字段名保持 AOSP 的 {@code mStyle}——UI 桥快照按该字段名读取。
 */
public class StyleSpan extends MetricAffectingSpan implements ParcelableSpan {

    private final int mStyle;

    public StyleSpan(int style) {
        mStyle = style;
    }

    public StyleSpan(Parcel src) {
        mStyle = src != null ? src.readInt() : 0;
    }

    public int getStyle() {
        return mStyle;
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
        Typeface old = paint.getTypeface();
        if (old == null) return;
        int newStyle = old.getStyle() | mStyle;
        if (newStyle != old.getStyle()) {
            paint.setTypeface(Typeface.create(old, newStyle));
        }
    }

    @Override
    public int getSpanTypeId() {
        return 7;
    }

    @Override
    public int describeContents() {
        return 0;
    }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        if (dest != null) dest.writeInt(mStyle);
    }
}
