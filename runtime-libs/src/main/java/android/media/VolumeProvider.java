package android.media;

/** Application-provided media volume controller. */
public abstract class VolumeProvider {
    public static final int VOLUME_CONTROL_FIXED = 0;
    public static final int VOLUME_CONTROL_RELATIVE = 1;
    public static final int VOLUME_CONTROL_ABSOLUTE = 2;

    private final int mControlType;
    private final int mMaxVolume;
    private int mCurrentVolume;

    public VolumeProvider(int volumeControl, int maxVolume, int currentVolume) {
        mControlType = volumeControl;
        mMaxVolume = maxVolume;
        mCurrentVolume = currentVolume;
    }

    public final int getVolumeControl() {
        return mControlType;
    }

    public final int getMaxVolume() {
        return mMaxVolume;
    }

    public final int getCurrentVolume() {
        return mCurrentVolume;
    }

    public final void setCurrentVolume(int currentVolume) {
        mCurrentVolume = currentVolume;
        onVolumeChanged(currentVolume);
    }

    public void onVolumeChanged(int volume) {}

    public void onAdjustVolume(int direction) {}

    public void onSetVolume(int volume) {}
}
