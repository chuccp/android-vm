package android.text.style;

import android.os.Parcel;
import android.text.ParcelableSpan;
import android.text.TextPaint;

/**
 * AOSP android.text.style.RelativeSizeSpan：按比例缩放区间字号。
 *
 * <p>字段名保持 AOSP 的 {@code mProportion}——UI 桥快照按该字段名读取。
 */
public class RelativeSizeSpan extends MetricAffectingSpan implements ParcelableSpan {

    private final float mProportion;

    public RelativeSizeSpan(float proportion) {
        mProportion = proportion;
    }

    public RelativeSizeSpan(Parcel src) {
        mProportion = src != null ? src.readFloat() : 1.0f;
    }

    public float getSizeChange() {
        return mProportion;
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
        paint.setTextSize(paint.getTextSize() * mProportion);
    }

    @Override
    public int getSpanTypeId() {
        return 3;
    }

    @Override
    public int describeContents() {
        return 0;
    }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        if (dest != null) dest.writeFloat(mProportion);
    }
}
