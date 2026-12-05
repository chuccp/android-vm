package android.view;

import android.os.Parcel;
import android.os.Parcelable;

/** Frame timing captured across a window animation. */
public final class WindowAnimationFrameStats extends FrameStats implements Parcelable {
    WindowAnimationFrameStats() { }

    private WindowAnimationFrameStats(Parcel in) {
        refreshPeriodNano = in.readLong();
        framesPresentedTimeNano = in.createLongArray();
        if (framesPresentedTimeNano == null) framesPresentedTimeNano = new long[0];
    }

    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel out, int flags) {
        out.writeLong(refreshPeriodNano);
        out.writeLongArray(framesPresentedTimeNano);
    }
    @Override public String toString() {
        return "WindowAnimationFrameStats{refreshPeriodNano=" + refreshPeriodNano
                + ", frameCount=" + getFrameCount() + '}';
    }
    public static final Parcelable.Creator<WindowAnimationFrameStats> CREATOR =
            new Parcelable.Creator<WindowAnimationFrameStats>() {
                @Override public WindowAnimationFrameStats createFromParcel(Parcel in) {
                    return new WindowAnimationFrameStats(in);
                }
                @Override public WindowAnimationFrameStats[] newArray(int size) {
                    return new WindowAnimationFrameStats[size];
                }
            };
}
