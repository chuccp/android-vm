package android.text.style;

import android.os.Parcel;
import android.text.ParcelableSpan;
import android.text.TextPaint;

/**
 * AOSP android.text.style.StrikethroughSpan：区间删除线。
 */
public class StrikethroughSpan extends CharacterStyle implements ParcelableSpan {

    public StrikethroughSpan() {
    }

    public StrikethroughSpan(Parcel src) {
    }

    @Override
    public void updateDrawState(TextPaint ds) {
        if (ds != null) ds.setStrikeThruText(true);
    }

    @Override
    public int getSpanTypeId() {
        return 5;
    }

    @Override
    public int describeContents() {
        return 0;
    }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
    }
}
