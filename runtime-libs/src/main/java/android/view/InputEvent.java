package android.view;

import android.os.Parcel;
import android.os.Parcelable;

/** Base type for key, motion and generic input events. */
public abstract class InputEvent implements Parcelable {
    private InputDevice cachedDevice;
    private int cachedDeviceId = Integer.MIN_VALUE;

    public abstract int getDeviceId();
    public abstract long getEventTime();
    public abstract int getSource();

    public final InputDevice getDevice() {
        int id = getDeviceId();
        if (id != cachedDeviceId) {
            cachedDevice = InputDevice.getDevice(id);
            cachedDeviceId = id;
        }
        return cachedDevice;
    }

    public boolean isFromSource(int source) {
        return (getSource() & source) == source;
    }

    @Override public int describeContents() { return 0; }

    public static final Parcelable.Creator<InputEvent> CREATOR =
            new Parcelable.Creator<InputEvent>() {
                @Override public InputEvent createFromParcel(Parcel in) { return null; }
                @Override public InputEvent[] newArray(int size) {
                    return new InputEvent[size];
                }
            };
}
