package android.companion;

/** android.companion.AssociationRequest（AOSP 公开面补齐）。 */
public final class AssociationRequest implements android.os.Parcelable {
    public static final android.os.Parcelable.Creator<AssociationRequest> CREATOR = null;

    private AssociationRequest() {
    }

    @Override
    public int describeContents() {
        return 0;
    }

    @Override
    public void writeToParcel(android.os.Parcel dest, int flags) {
    }

    public static final class Builder {
        private DeviceFilter<?> mDeviceFilter;
        private boolean mSingleDevice;
        private String mDisplayName;

        public Builder() {
        }

        public Builder setDeviceFilter(DeviceFilter<?> deviceFilter) {
            mDeviceFilter = deviceFilter;
            return this;
        }

        public Builder setSingleDevice(boolean singleDevice) {
            mSingleDevice = singleDevice;
            return this;
        }

        public Builder setDisplayName(String displayName) {
            mDisplayName = displayName;
            return this;
        }

        public Builder addDeviceFilter(DeviceFilter<?> deviceFilter) {
            mDeviceFilter = deviceFilter;
            return this;
        }

        public AssociationRequest build() {
            return new AssociationRequest();
        }
    }
}
