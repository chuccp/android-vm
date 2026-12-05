package android.view;

import android.os.Parcel;
import android.os.Parcelable;

/** Revocable URI permissions granted for one drag-and-drop operation. */
public final class DragAndDropPermissions implements Parcelable {
    private boolean released;
    private final int flags;

    DragAndDropPermissions(int flags) {
        this.flags = flags;
    }

    private DragAndDropPermissions(Parcel in) {
        flags = in.readInt();
        released = in.readInt() != 0;
    }

    public void release() {
        released = true;
    }

    public boolean isReleased() { return released; }
    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel out, int parcelFlags) {
        out.writeInt(flags);
        out.writeInt(released ? 1 : 0);
    }
    public static final Parcelable.Creator<DragAndDropPermissions> CREATOR =
            new Parcelable.Creator<DragAndDropPermissions>() {
                @Override public DragAndDropPermissions createFromParcel(Parcel in) {
                    return new DragAndDropPermissions(in);
                }
                @Override public DragAndDropPermissions[] newArray(int size) {
                    return new DragAndDropPermissions[size];
                }
            };
}
