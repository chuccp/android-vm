package android.view.autofill;

import android.os.Parcel;
import android.os.Parcelable;
import android.view.View;

public final class AutofillId implements Parcelable {
    private final int viewId;
    private final int virtualId;
    private final int sessionId;

    public static AutofillId create(View view, int virtualId) {
        if (view == null) throw new NullPointerException("view");
        return new AutofillId(view.getId(), virtualId, 0);
    }
    public AutofillId(int viewId, int virtualId, int sessionId) {
        this.viewId = viewId;
        this.virtualId = virtualId;
        this.sessionId = sessionId;
    }
    private AutofillId(Parcel in) {
        viewId = in.readInt();
        virtualId = in.readInt();
        sessionId = in.readInt();
    }
    public int getViewId() { return viewId; }
    public int getAutofillVirtualId() { return virtualId; }
    public int getSessionId() { return sessionId; }
    public boolean isVirtual() { return virtualId >= 0; }
    public boolean isInAutofillSession() { return sessionId != 0; }
    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel out, int flags) {
        out.writeInt(viewId);
        out.writeInt(virtualId);
        out.writeInt(sessionId);
    }
    @Override public boolean equals(Object other) {
        if (!(other instanceof AutofillId)) return false;
        AutofillId id = (AutofillId) other;
        return viewId == id.viewId && virtualId == id.virtualId
                && sessionId == id.sessionId;
    }
    @Override public int hashCode() { return 31 * (31 * viewId + virtualId) + sessionId; }
    @Override public String toString() {
        return "AutofillId{" + viewId + ':' + virtualId + ':' + sessionId + '}';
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
