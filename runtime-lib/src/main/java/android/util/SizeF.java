package android.util;

import android.os.Parcel;
import android.os.Parcelable;

/**
 * 浮点尺寸对（AOSP android.util.SizeF 公开面）。
 *
 * <p>本 VM 的类供给只来自 lib/内建/dex 链（不按名回落宿主实现），此前缺 SizeF 会让
 * {@code Parcel.writeSizeF/readSizeF} 与 {@code Bundle.putSizeF/getSizeF} 只能落成
 * 「NoOp / 返回 null」的桩——那是静默丢数据。这里按 AOSP 语义补齐类供给。
 */
public final class SizeF implements Parcelable {
    private final float mWidth;
    private final float mHeight;

    public SizeF(float width, float height) {
        mWidth = width;
        mHeight = height;
    }

    public float getWidth() { return mWidth; }

    public float getHeight() { return mHeight; }

    @Override
    public boolean equals(Object obj) {
        if (obj == null) return false;
        if (this == obj) return true;
        if (obj instanceof SizeF) {
            SizeF other = (SizeF) obj;
            return mWidth == other.mWidth && mHeight == other.mHeight;
        }
        return false;
    }

    @Override
    public int hashCode() {
        return Float.floatToIntBits(mWidth) * 31 + Float.floatToIntBits(mHeight);
    }

    @Override
    public String toString() { return mWidth + "x" + mHeight; }

    public static SizeF parseSize(String string) throws NumberFormatException {
        if (string == null) throw new IllegalArgumentException("string must not be null");
        int sep = string.indexOf('x');
        if (sep < 0) sep = string.indexOf('*');
        if (sep < 0) throw new NumberFormatException("Invalid SizeF: " + string);
        float w = Float.parseFloat(string.substring(0, sep).trim());
        float h = Float.parseFloat(string.substring(sep + 1).trim());
        return new SizeF(w, h);
    }

    @Override
    public int describeContents() { return 0; }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        dest.writeFloat(mWidth);
        dest.writeFloat(mHeight);
    }

    public static final Parcelable.Creator<SizeF> CREATOR = new Parcelable.Creator<SizeF>() {
        @Override
        public SizeF createFromParcel(Parcel source) {
            float w = source.readFloat();
            float h = source.readFloat();
            return new SizeF(w, h);
        }

        @Override
        public SizeF[] newArray(int size) { return new SizeF[size]; }
    };
}
