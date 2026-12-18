package android.text.style;

import android.os.Parcel;
import android.text.ParcelableSpan;
import android.text.TextPaint;

/**
 * AOSP android.text.style.ForegroundColorSpan：区间前景色。
 *
 * <p>字段名保持 AOSP 的 {@code mColor}——UI 桥快照按该字段名读取。
 */
public class ForegroundColorSpan extends CharacterStyle implements ParcelableSpan {

    private final int mColor;

    public ForegroundColorSpan(int color) {
        mColor = color;
    }

    public ForegroundColorSpan(Parcel src) {
        mColor = src != null ? src.readInt() : 0;
    }

    public int getForegroundColor() {
        return mColor;
    }

    @Override
    public void updateDrawState(TextPaint ds) {
        if (ds != null) ds.setColor(mColor);
    }

    @Override
    public int getSpanTypeId() {
        return 2;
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
