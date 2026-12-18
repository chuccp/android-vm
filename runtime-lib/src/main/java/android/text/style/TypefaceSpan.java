package android.text.style;

import android.graphics.Typeface;
import android.os.Parcel;
import android.text.ParcelableSpan;
import android.text.TextPaint;

/**
 * AOSP android.text.style.TypefaceSpan：区间字体族。
 *
 * <p>字段名保持 AOSP 的 {@code mFamily}——UI 桥快照按该字段名读取。
 */
public class TypefaceSpan extends MetricAffectingSpan implements ParcelableSpan {

    private final String mFamily;

    public TypefaceSpan(String family) {
        mFamily = family;
    }

    public TypefaceSpan(Parcel src) {
        String s = src != null ? src.readString() : null;
        mFamily = s;
    }

    public String getFamily() {
        return mFamily;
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
        if (paint == null || mFamily == null) return;
        int oldStyle = paint.getTypeface() != null ? paint.getTypeface().getStyle() : 0;
        paint.setTypeface(Typeface.create(mFamily, oldStyle));
    }

    @Override
    public int getSpanTypeId() {
        return 13;
    }

    @Override
    public int describeContents() {
        return 0;
    }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        if (dest != null) dest.writeString(mFamily);
    }
}
