package android.view;

import java.util.Arrays;

/** Base frame-timing statistics in nanoseconds. */
public abstract class FrameStats {
    public static final long UNDEFINED_TIME_NANO = -1L;
    protected long refreshPeriodNano;
    protected long[] framesPresentedTimeNano = new long[0];

    public FrameStats() { }

    protected FrameStats(long refreshPeriodNano, long[] presented) {
        this.refreshPeriodNano = refreshPeriodNano;
        this.framesPresentedTimeNano = presented == null ? new long[0] : presented.clone();
        Arrays.sort(this.framesPresentedTimeNano);
    }

    public final long getRefreshPeriodNano() { return refreshPeriodNano; }
    public final int getFrameCount() { return framesPresentedTimeNano.length; }
    public final long getStartTimeNano() {
        return framesPresentedTimeNano.length == 0
                ? UNDEFINED_TIME_NANO : framesPresentedTimeNano[0];
    }
    public final long getEndTimeNano() {
        return framesPresentedTimeNano.length == 0
                ? UNDEFINED_TIME_NANO
                : framesPresentedTimeNano[framesPresentedTimeNano.length - 1];
    }
    public final long getFramePresentedTimeNano(int index) {
        return framesPresentedTimeNano[index];
    }
}
