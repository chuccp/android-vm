package android.companion;

/** android.companion.DeviceFilter（AOSP 公开面补齐）。 */
public abstract class DeviceFilter<T> implements android.os.Parcelable {
    protected abstract boolean matches(T device);

    protected abstract String getDeviceTypeString();

    @Override
    public int describeContents() {
        return 0;
    }

    @Override
    public void writeToParcel(android.os.Parcel dest, int flags) {
    }
}
