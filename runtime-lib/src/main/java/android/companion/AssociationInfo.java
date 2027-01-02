package android.companion;

/** android.companion.AssociationInfo（AOSP 公开面补齐）。 */
public final class AssociationInfo implements android.os.Parcelable {
    public static final android.os.Parcelable.Creator<AssociationInfo> CREATOR = null;

    public int getId() { return 0; }
    public int getUserId() { return 0; }
    public String getDeviceMacAddress() { return null; }
    public CharSequence getDisplayName() { return null; }

    @Override
    public int describeContents() { return 0; }

    @Override
    public void writeToParcel(android.os.Parcel dest, int flags) {}
}
