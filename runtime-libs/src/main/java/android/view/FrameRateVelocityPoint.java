package android.view;

import android.os.Parcel;
import android.os.Parcelable;

/** Frame-rate versus scroll-velocity control point. */
public final class FrameRateVelocityPoint implements Parcelable {
    private final float frameRate;
    private final float dpPerSecond;

    public FrameRateVelocityPoint(float frameRate, float dpPerSecond) {
        this.frameRate = frameRate;
        this.dpPerSecond = dpPerSecond;
    }

    private FrameRateVelocityPoint(Parcel in) {
        frameRate = in.readFloat();
        dpPerSecond = in.readFloat();
    }

    public float getFramePerSecond() { return frameRate; }
    public float getDpPerSecond() { return dpPerSecond; }
    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel out, int flags) {
        out.writeFloat(frameRate);
        out.writeFloat(dpPerSecond);
    }
    @Override public boolean equals(Object other) {
        if (!(other instanceof FrameRateVelocityPoint)) return false;
        FrameRateVelocityPoint point = (FrameRateVelocityPoint) other;
        return Float.compare(frameRate, point.frameRate) == 0
                && Float.compare(dpPerSecond, point.dpPerSecond) == 0;
    }
    @Override public int hashCode() {
        return 31 * Float.floatToIntBits(frameRate) + Float.floatToIntBits(dpPerSecond);
    }
    public static final Parcelable.Creator<FrameRateVelocityPoint> CREATOR =
            new Parcelable.Creator<FrameRateVelocityPoint>() {
                @Override public FrameRateVelocityPoint createFromParcel(Parcel in) {
                    return new FrameRateVelocityPoint(in);
                }
                @Override public FrameRateVelocityPoint[] newArray(int size) {
                    return new FrameRateVelocityPoint[size];
                }
            };
}
