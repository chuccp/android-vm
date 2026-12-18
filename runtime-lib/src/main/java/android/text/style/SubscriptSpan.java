package android.text.style;

import android.os.Parcel;
import android.text.ParcelableSpan;
import android.text.TextPaint;

/**
 * AOSP android.text.style.SubscriptSpan：区间下标。
 */
public class SubscriptSpan extends MetricAffectingSpan implements ParcelableSpan {

    public SubscriptSpan() {
    }

    public SubscriptSpan(Parcel src) {
    }

    @Override
    public void updateDrawState(TextPaint ds) {
        if (ds != null) ds.baselineShift -= (int) (ds.getTextSize() * 0.2f);
    }

    @Override
    public void updateMeasureState(TextPaint paint) {
        if (paint != null) paint.baselineShift -= (int) (paint.getTextSize() * 0.2f);
    }

    @Override
    public int getSpanTypeId() {
        return 11;
    }

    @Override
    public int describeContents() {
        return 0;
    }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
    }
}
