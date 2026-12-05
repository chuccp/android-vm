package android.view;

import android.os.Parcel;
import android.os.Parcelable;

/** Sanitized motion-event values. */
public final class VerifiedMotionEvent extends VerifiedInputEvent {
    private final int actionMasked;
    private final int buttonState;
    private final long downTimeNanos;
    private final int flags;
    private final int metaState;
    private final float rawX;
    private final float rawY;

    VerifiedMotionEvent(int deviceId, int displayId, long eventTimeNanos, int source,
                        int actionMasked, int buttonState, long downTimeNanos,
                        int flags, int metaState, float rawX, float rawY) {
        super(deviceId, displayId, eventTimeNanos, source);
        this.actionMasked = actionMasked;
        this.buttonState = buttonState;
        this.downTimeNanos = downTimeNanos;
        this.flags = flags;
        this.metaState = metaState;
        this.rawX = rawX;
        this.rawY = rawY;
    }

    private VerifiedMotionEvent(Parcel in) {
        super(in);
        actionMasked = in.readInt();
        buttonState = in.readInt();
        downTimeNanos = in.readLong();
        flags = in.readInt();
        metaState = in.readInt();
        rawX = in.readFloat();
        rawY = in.readFloat();
    }

    public int getActionMasked() { return actionMasked; }
    public int getButtonState() { return buttonState; }
    public long getDownTimeNanos() { return downTimeNanos; }
    public Boolean getFlag(int flag) {
        int known = MotionEvent.FLAG_WINDOW_IS_OBSCURED
                | MotionEvent.FLAG_WINDOW_IS_PARTIALLY_OBSCURED
                | MotionEvent.FLAG_TAINTED;
        return (flag & known) == 0 ? null : (flags & flag) != 0;
    }
    public int getMetaState() { return metaState; }
    public float getRawX() { return rawX; }
    public float getRawY() { return rawY; }
    @Override public int describeContents() { return super.describeContents(); }
    @Override public void writeToParcel(Parcel out, int parcelFlags) {
        super.writeToParcel(out, parcelFlags);
        out.writeInt(actionMasked);
        out.writeInt(buttonState);
        out.writeLong(downTimeNanos);
        out.writeInt(flags);
        out.writeInt(metaState);
        out.writeFloat(rawX);
        out.writeFloat(rawY);
    }
    @Override public boolean equals(Object other) {
        if (!super.equals(other)) return false;
        VerifiedMotionEvent event = (VerifiedMotionEvent) other;
        return actionMasked == event.actionMasked && buttonState == event.buttonState
                && downTimeNanos == event.downTimeNanos && flags == event.flags
                && metaState == event.metaState
                && Float.compare(rawX, event.rawX) == 0
                && Float.compare(rawY, event.rawY) == 0;
    }
    @Override public int hashCode() {
        int result = super.hashCode();
        result = 31 * result + actionMasked;
        result = 31 * result + buttonState;
        result = 31 * result + (int) (downTimeNanos ^ (downTimeNanos >>> 32));
        result = 31 * result + flags;
        result = 31 * result + metaState;
        result = 31 * result + Float.floatToIntBits(rawX);
        return 31 * result + Float.floatToIntBits(rawY);
    }
    public static final Parcelable.Creator<VerifiedMotionEvent> CREATOR =
            new Parcelable.Creator<VerifiedMotionEvent>() {
                @Override public VerifiedMotionEvent createFromParcel(Parcel in) {
                    return new VerifiedMotionEvent(in);
                }
                @Override public VerifiedMotionEvent[] newArray(int size) {
                    return new VerifiedMotionEvent[size];
                }
            };
}
