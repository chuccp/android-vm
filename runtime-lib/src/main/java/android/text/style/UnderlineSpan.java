package android.text.style;

import android.os.Parcel;
import android.text.ParcelableSpan;
import android.text.TextPaint;

/**
 * AOSP android.text.style.UnderlineSpan：区间下划线。
 */
public class UnderlineSpan extends CharacterStyle implements ParcelableSpan {

    public UnderlineSpan() {
    }

    public UnderlineSpan(Parcel src) {
    }

    @Override
    public void updateDrawState(TextPaint ds) {
        if (ds != null) ds.setUnderlineText(true);
    }

    @Override
    public int getSpanTypeId() {
        return 6;
    }

    @Override
    public int describeContents() {
        return 0;
    }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
    }
}
