package android.autofill;

import android.os.Parcel;
import android.os.Parcelable;

/** Stable identity of a view or virtual view in the autofill hierarchy. */
public final class AutofillId implements Parcelable {
    private final int viewId;
    private final int virtualId;

    public AutofillId(int viewId) {
        this(viewId, -1);
    }

    public AutofillId(int viewId, int virtualId) {
        this.viewId = viewId;
        this.virtualId = virtualId;
    }

    private AutofillId(Parcel in) {
        viewId = in.readInt();
        virtualId = in.readInt();
    }

    public int getViewId() { return viewId; }
    public int getVirtualId() { return virtualId; }
    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel out, int flags) {
        out.writeInt(viewId);
        out.writeInt(virtualId);
    }
    @Override public boolean equals(Object other) {
        if (!(other instanceof AutofillId)) return false;
        AutofillId id = (AutofillId) other;
        return viewId == id.viewId && virtualId == id.virtualId;
    }
    @Override public int hashCode() { return 31 * viewId + virtualId; }
    @Override public String toString() {
        return virtualId < 0 ? String.valueOf(viewId) : viewId + ":" + virtualId;
    }
    public static final Parcelable.Creator<AutofillId> CREATOR =
            new Parcelable.Creator<AutofillId>() {
                @Override public AutofillId createFromParcel(Parcel in) {
                    return new AutofillId(in);
                }
                @Override public AutofillId[] newArray(int size) {
                    return new AutofillId[size];
                }
            };
}
