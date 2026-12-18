package android.text.style;

import android.os.Parcel;
import android.text.ParcelableSpan;
import android.text.TextPaint;

/**
 * AOSP android.text.style.ScaleXSpan：区间横向缩放。
 */
public class ScaleXSpan extends MetricAffectingSpan implements ParcelableSpan {

    private final float mScaleX;

    public ScaleXSpan(float proportion) {
        mScaleX = proportion;
    }

    public ScaleXSpan(Parcel src) {
        mScaleX = src != null ? src.readFloat() : 1.0f;
    }

    public float getScaleX() {
        return mScaleX;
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
        if (paint != null) paint.setTextScaleX(paint.getTextScaleX() * mScaleX);
    }

    @Override
    public int getSpanTypeId() {
        return 22;
    }

    @Override
    public int describeContents() {
        return 0;
    }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        if (dest != null) dest.writeFloat(mScaleX);
    }
}
