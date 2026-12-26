package android.os;

/** Guest side minimal ParcelUuid (AOSP public surface). */
public final class ParcelUuid implements Parcelable {
    public static final Parcelable.Creator<ParcelUuid> CREATOR =
            new Parcelable.Creator<ParcelUuid>() {
                @Override public ParcelUuid createFromParcel(Parcel source) { return null; }
                @Override public ParcelUuid[] newArray(int size) { return new ParcelUuid[size]; }
            };

    private final java.util.UUID mUuid;

    public ParcelUuid(java.util.UUID uuid) {
        mUuid = uuid;
    }

    public static ParcelUuid fromString(String uuid) {
        if (uuid == null) return null;
        try {
            return new ParcelUuid(java.util.UUID.fromString(uuid));
        } catch (Throwable ignored) {
            return null;
        }
    }

    public java.util.UUID getUuid() { return mUuid; }

    @Override public String toString() { return mUuid == null ? "null" : mUuid.toString(); }

    @Override public int hashCode() { return mUuid == null ? 0 : mUuid.hashCode(); }

    @Override public boolean equals(Object object) {
        if (this == object) return true;
        if (!(object instanceof ParcelUuid)) return false;
        java.util.UUID other = ((ParcelUuid) object).mUuid;
        return mUuid == null ? other == null : mUuid.equals(other);
    }

    @Override public int describeContents() { return 0; }

    @Override public void writeToParcel(Parcel dest, int flags) {
    }
}