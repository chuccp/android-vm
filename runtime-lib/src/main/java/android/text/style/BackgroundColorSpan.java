package android.text.style;

import android.os.Parcel;
import android.text.ParcelableSpan;
import android.text.TextPaint;

/**
 * AOSP android.text.style.BackgroundColorSpan：区间背景色。
 */
public class BackgroundColorSpan extends CharacterStyle implements ParcelableSpan {

    private final int mColor;

    public BackgroundColorSpan(int color) {
        mColor = color;
    }

    public BackgroundColorSpan(Parcel src) {
        mColor = src != null ? src.readInt() : 0;
    }

    public int getBackgroundColor() {
        return mColor;
    }

    @Override
    public void updateDrawState(TextPaint ds) {
        if (ds != null) ds.bgColor = mColor;
    }

    @Override
    public int getSpanTypeId() {
        return 1;
    }

    @Override
    public int describeContents() {
        return 0;
    }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        if (dest != null) dest.writeInt(mColor);
    }
}
