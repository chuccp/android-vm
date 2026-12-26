package android.bluetooth.le;

import android.os.Parcel;
import android.os.ParcelUuid;
import android.os.Parcelable;
import android.util.SparseArray;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/** Guest side minimal AdvertiseData / Builder（AOSP public surface）。 */
public final class AdvertiseData implements Parcelable {
    public static final Parcelable.Creator<AdvertiseData> CREATOR =
            new Parcelable.Creator<AdvertiseData>() {
                @Override public AdvertiseData createFromParcel(Parcel source) { return null; }
                @Override public AdvertiseData[] newArray(int size) { return new AdvertiseData[size]; }
            };

    private boolean mIncludeTxPowerLevel;
    private boolean mIncludeDeviceName;
    private final List<ParcelUuid> mServiceUuids = new ArrayList<ParcelUuid>();
    private final List<ParcelUuid> mServiceSolicitationUuids = new ArrayList<ParcelUuid>();
    private final SparseArray<byte[]> mManufacturerSpecificData =
            new SparseArray<byte[]>();
    private final Map<ParcelUuid, byte[]> mServiceData = new HashMap<ParcelUuid, byte[]>();

    private AdvertiseData() {}

    private AdvertiseData(Builder b) {
        mIncludeTxPowerLevel = b.mIncludeTxPowerLevel;
        mIncludeDeviceName = b.mIncludeDeviceName;
        mServiceUuids.addAll(b.mServiceUuids);
        mServiceSolicitationUuids.addAll(b.mServiceSolicitationUuids);
        for (int i = 0; i < b.mManufacturerSpecificData.size(); i++) {
            mManufacturerSpecificData.put(b.mManufacturerSpecificData.keyAt(i),
                    b.mManufacturerSpecificData.valueAt(i));
        }
        mServiceData.putAll(b.mServiceData);
    }

    public static final class Builder {
        private boolean mIncludeTxPowerLevel;
        private boolean mIncludeDeviceName;
        private final List<ParcelUuid> mServiceUuids = new ArrayList<ParcelUuid>();
        private final List<ParcelUuid> mServiceSolicitationUuids =
                new ArrayList<ParcelUuid>();
        private final SparseArray<byte[]> mManufacturerSpecificData =
                new SparseArray<byte[]>();
        private final Map<ParcelUuid, byte[]> mServiceData =
                new HashMap<ParcelUuid, byte[]>();

        public Builder() {}

        public Builder setIncludeTxPowerLevel(boolean includeTxPowerLevel) {
            mIncludeTxPowerLevel = includeTxPowerLevel;
            return this;
        }

        public Builder setIncludeDeviceName(boolean includeDeviceName) {
            mIncludeDeviceName = includeDeviceName;
            return this;
        }

        public Builder addServiceUuid(ParcelUuid serviceUuid) {
            if (serviceUuid != null) mServiceUuids.add(serviceUuid);
            return this;
        }

        public Builder addServiceSolicitationUuid(ParcelUuid serviceSolicitationUuid) {
            if (serviceSolicitationUuid != null) {
                mServiceSolicitationUuids.add(serviceSolicitationUuid);
            }
            return this;
        }

        public Builder addManufacturerData(int manufacturerId, byte[] data) {
            mManufacturerSpecificData.put(manufacturerId, data);
            return this;
        }

        public Builder addServiceData(ParcelUuid serviceDataUuid, byte[] data) {
            mServiceData.put(serviceDataUuid, data);
            return this;
        }

        public AdvertiseData build() { return new AdvertiseData(this); }
    }

    @Override public int hashCode() { return 0; }
    @Override public boolean equals(Object obj) { return this == obj; }
    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel dest, int flags) {}

    public List<ParcelUuid> getServiceUuids() { return mServiceUuids; }
    public List<ParcelUuid> getServiceSolicitationUuids() { return mServiceSolicitationUuids; }
    public SparseArray<byte[]> getManufacturerSpecificData() {
        return mManufacturerSpecificData;
    }
    public Map<ParcelUuid, byte[]> getServiceData() { return mServiceData; }
    public boolean getIncludeTxPowerLevel() { return mIncludeTxPowerLevel; }
    public boolean getIncludeDeviceName() { return mIncludeDeviceName; }
}