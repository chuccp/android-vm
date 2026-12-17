package android.graphics;

import android.os.Parcel;
import android.os.Parcelable;

/**
 * 浮点二维点（AOSP android.graphics.PointF 公开面）。
 * 供 Material/ShapeAppearance、Path 及 UI 组件使用；
 * 字段 x/y 为 public，方法与 AOSP 语义一致。
 */
public class PointF implements Parcelable {
    public float x;
    public float y;

    public PointF() {
    }

    public PointF(float x, float y) {
        this.x = x;
        this.y = y;
    }

    public PointF(Point p) {
        if (p != null) {
            this.x = p.x;
            this.y = p.y;
        }
    }

    public final void set(float x, float y) {
        this.x = x;
        this.y = y;
    }

    public final void set(PointF p) {
        if (p != null) {
            this.x = p.x;
            this.y = p.y;
        }
    }

    public final void negate() {
        x = -x;
        y = -y;
    }

    public final void offset(float dx, float dy) {
        x += dx;
        y += dy;
    }

    public final boolean equals(float x, float y) {
        return this.x == x && this.y == y;
    }

    public final float length() {
        return length(x, y);
    }

    public static float length(float x, float y) {
        return (float) Math.sqrt(x * x + y * y);
    }

    @Override
    public boolean equals(Object o) {
        if (this == o) return true;
        if (!(o instanceof PointF)) return false;
        PointF p = (PointF) o;
        return Float.floatToIntBits(x) == Float.floatToIntBits(p.x)
                && Float.floatToIntBits(y) == Float.floatToIntBits(p.y);
    }

    @Override
    public int hashCode() {
        return 31 * Float.floatToIntBits(x) + Float.floatToIntBits(y);
    }

    @Override
    public String toString() {
        return "PointF(" + x + ", " + y + ")";
    }

    @Override
    public int describeContents() {
        return 0;
    }

    @Override
    public void writeToParcel(Parcel out, int flags) {
        out.writeFloat(x);
        out.writeFloat(y);
    }

    public static final Parcelable.Creator<PointF> CREATOR =
            new Parcelable.Creator<PointF>() {
                @Override
                public PointF createFromParcel(Parcel in) {
                    PointF r = new PointF();
                    r.x = in.readFloat();
                    r.y = in.readFloat();
                    return r;
                }

                @Override
                public PointF[] newArray(int size) {
                    return new PointF[size];
                }
            };
}