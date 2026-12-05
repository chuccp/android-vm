package android.view;

import android.os.Parcel;
import android.os.Parcelable;

/** Sanitized event values that can be trusted across a process boundary. */
public abstract class VerifiedInputEvent implements Parcelable {
    protected final int deviceId;
    protected final int displayId;
    protected final long eventTimeNanos;
    protected final int source;

    VerifiedInputEvent(int deviceId, int displayId, long eventTimeNanos, int source) {
        this.deviceId = deviceId;
        this.displayId = displayId;
        this.eventTimeNanos = eventTimeNanos;
        this.source = source;
    }

    VerifiedInputEvent(Parcel in) {
        deviceId = in.readInt();
        displayId = in.readInt();
        eventTimeNanos = in.readLong();
        source = in.readInt();
    }

    public int getDeviceId() { return deviceId; }
    public int getDisplayId() { return displayId; }
    public long getEventTimeNanos() { return eventTimeNanos; }
    public int getSource() { return source; }
    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel out, int flags) {
        out.writeInt(deviceId);
        out.writeInt(displayId);
        out.writeLong(eventTimeNanos);
        out.writeInt(source);
    }
    @Override public boolean equals(Object other) {
        if (other == null || other.getClass() != getClass()) return false;
        VerifiedInputEvent event = (VerifiedInputEvent) other;
        return deviceId == event.deviceId && displayId == event.displayId
                && eventTimeNanos == event.eventTimeNanos && source == event.source;
    }
    @Override public int hashCode() {
        int result = deviceId;
        result = 31 * result + displayId;
        result = 31 * result + (int) (eventTimeNanos ^ (eventTimeNanos >>> 32));
        return 31 * result + source;
    }

    public static final Parcelable.Creator<VerifiedInputEvent> CREATOR =
            new Parcelable.Creator<VerifiedInputEvent>() {
                @Override public VerifiedInputEvent createFromParcel(Parcel in) {
                    return null;
                }
                @Override public VerifiedInputEvent[] newArray(int size) {
                    return new VerifiedInputEvent[size];
                }
            };
}
