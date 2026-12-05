package android.view;

import android.content.ClipData;
import android.content.ClipDescription;
import android.os.Parcel;
import android.os.Parcelable;

/** Drag-and-drop event payload carrying ClipData, coordinates and result state. */
public class DragEvent implements Parcelable {
    public static final int ACTION_DRAG_STARTED = 1;
    public static final int ACTION_DRAG_LOCATION = 2;
    public static final int ACTION_DROP = 3;
    public static final int ACTION_DRAG_ENDED = 4;
    public static final int ACTION_DRAG_ENTERED = 5;
    public static final int ACTION_DRAG_EXITED = 6;

    private final int action;
    private final float x;
    private final float y;
    private final ClipData clipData;
    private final ClipDescription clipDescription;
    private final Object localState;
    private boolean result;

    public DragEvent(int action, float x, float y, ClipData clipData, Object localState) {
        this.action = action;
        this.x = x;
        this.y = y;
        this.clipData = clipData;
        this.clipDescription = clipData == null ? null : clipData.getDescription();
        this.localState = localState;
    }

    private DragEvent(Parcel in) {
        action = in.readInt();
        x = in.readFloat();
        y = in.readFloat();
        clipData = in.readParcelable(ClipData.class.getClassLoader());
        clipDescription = in.readParcelable(ClipDescription.class.getClassLoader());
        localState = null;
        result = in.readInt() != 0;
    }

    public int getAction() { return action; }
    public float getX() { return x; }
    public float getY() { return y; }
    public ClipData getClipData() { return clipData; }
    public ClipDescription getClipDescription() { return clipDescription; }
    public Object getLocalState() { return localState; }
    public boolean getResult() { return result; }

    @Override public int describeContents() { return 0; }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        dest.writeInt(action);
        dest.writeFloat(x);
        dest.writeFloat(y);
        dest.writeParcelable(clipData, flags);
        dest.writeParcelable(clipDescription, flags);
        dest.writeInt(result ? 1 : 0);
    }

    @Override
    public String toString() {
        return "DragEvent{action=" + action + ", x=" + x + ", y=" + y + "}";
    }

    public static final Parcelable.Creator<DragEvent> CREATOR =
            new Parcelable.Creator<DragEvent>() {
                @Override public DragEvent createFromParcel(Parcel in) { return new DragEvent(in); }
                @Override public DragEvent[] newArray(int size) { return new DragEvent[size]; }
            };
}
