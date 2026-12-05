package android.view;

import android.os.Parcel;
import android.os.Parcelable;

/** Sanitized key-event values. */
public final class VerifiedKeyEvent extends VerifiedInputEvent {
    private final int action;
    private final long downTimeNanos;
    private final int flags;
    private final int keyCode;
    private final int metaState;
    private final int repeatCount;
    private final int scanCode;

    VerifiedKeyEvent(int deviceId, int displayId, long eventTimeNanos, int source,
                     int action, long downTimeNanos, int flags, int keyCode,
                     int metaState, int repeatCount, int scanCode) {
        super(deviceId, displayId, eventTimeNanos, source);
        this.action = action;
        this.downTimeNanos = downTimeNanos;
        this.flags = flags;
        this.keyCode = keyCode;
        this.metaState = metaState;
        this.repeatCount = repeatCount;
        this.scanCode = scanCode;
    }

    private VerifiedKeyEvent(Parcel in) {
        super(in);
        action = in.readInt();
        downTimeNanos = in.readLong();
        flags = in.readInt();
        keyCode = in.readInt();
        metaState = in.readInt();
        repeatCount = in.readInt();
        scanCode = in.readInt();
    }

    public int getAction() { return action; }
    public long getDownTimeNanos() { return downTimeNanos; }
    public Boolean getFlag(int flag) {
        int known = KeyEvent.FLAG_SOFT_KEYBOARD | KeyEvent.FLAG_KEEP_TOUCH_MODE
                | KeyEvent.FLAG_FROM_SYSTEM | KeyEvent.FLAG_EDITOR_ACTION
                | KeyEvent.FLAG_CANCELED | KeyEvent.FLAG_VIRTUAL_HARD_KEY
                | KeyEvent.FLAG_LONG_PRESS | KeyEvent.FLAG_CANCELED_LONG_PRESS
                | KeyEvent.FLAG_TRACKING;
        return (flag & known) == 0 ? null : (flags & flag) != 0;
    }
    public int getKeyCode() { return keyCode; }
    public int getMetaState() { return metaState; }
    public int getRepeatCount() { return repeatCount; }
    public int getScanCode() { return scanCode; }
    @Override public int describeContents() { return super.describeContents(); }
    @Override public void writeToParcel(Parcel out, int parcelFlags) {
        super.writeToParcel(out, parcelFlags);
        out.writeInt(action);
        out.writeLong(downTimeNanos);
        out.writeInt(flags);
        out.writeInt(keyCode);
        out.writeInt(metaState);
        out.writeInt(repeatCount);
        out.writeInt(scanCode);
    }
    @Override public boolean equals(Object other) {
        if (!super.equals(other)) return false;
        VerifiedKeyEvent event = (VerifiedKeyEvent) other;
        return action == event.action && downTimeNanos == event.downTimeNanos
                && flags == event.flags && keyCode == event.keyCode
                && metaState == event.metaState && repeatCount == event.repeatCount
                && scanCode == event.scanCode;
    }
    @Override public int hashCode() {
        int result = super.hashCode();
        result = 31 * result + action;
        result = 31 * result + (int) (downTimeNanos ^ (downTimeNanos >>> 32));
        result = 31 * result + flags;
        result = 31 * result + keyCode;
        result = 31 * result + metaState;
        result = 31 * result + repeatCount;
        return 31 * result + scanCode;
    }
    public static final Parcelable.Creator<VerifiedKeyEvent> CREATOR =
            new Parcelable.Creator<VerifiedKeyEvent>() {
                @Override public VerifiedKeyEvent createFromParcel(Parcel in) {
                    return new VerifiedKeyEvent(in);
                }
                @Override public VerifiedKeyEvent[] newArray(int size) {
                    return new VerifiedKeyEvent[size];
                }
            };
}
