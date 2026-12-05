package android.view;

import android.os.Parcel;
import android.os.Parcelable;

/** Posted, ready and presented timestamps for window content frames. */
public final class WindowContentFrameStats extends FrameStats implements Parcelable {
    private long[] framesPostedTimeNano = new long[0];
    private long[] framesReadyTimeNano = new long[0];

    WindowContentFrameStats() { }

    private WindowContentFrameStats(Parcel in) {
        refreshPeriodNano = in.readLong();
        framesPostedTimeNano = in.createLongArray();
        framesReadyTimeNano = in.createLongArray();
        framesPresentedTimeNano = in.createLongArray();
        if (framesPostedTimeNano == null) framesPostedTimeNano = new long[0];
        if (framesReadyTimeNano == null) framesReadyTimeNano = new long[0];
        if (framesPresentedTimeNano == null) framesPresentedTimeNano = new long[0];
    }

    public long getFramePostedTimeNano(int index) { return framesPostedTimeNano[index]; }
    public long getFrameReadyTimeNano(int index) { return framesReadyTimeNano[index]; }
    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel out, int flags) {
        out.writeLong(refreshPeriodNano);
        out.writeLongArray(framesPostedTimeNano);
        out.writeLongArray(framesReadyTimeNano);
        out.writeLongArray(framesPresentedTimeNano);
    }
    @Override public String toString() {
        return "WindowContentFrameStats{refreshPeriodNano=" + refreshPeriodNano
                + ", frameCount=" + getFrameCount() + '}';
    }
    public static final Parcelable.Creator<WindowContentFrameStats> CREATOR =
            new Parcelable.Creator<WindowContentFrameStats>() {
                @Override public WindowContentFrameStats createFromParcel(Parcel in) {
                    return new WindowContentFrameStats(in);
                }
                @Override public WindowContentFrameStats[] newArray(int size) {
                    return new WindowContentFrameStats[size];
                }
            };
}
