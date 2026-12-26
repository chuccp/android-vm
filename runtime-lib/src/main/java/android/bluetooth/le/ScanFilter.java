package android.bluetooth.le;

import android.os.Parcel;
import android.os.ParcelUuid;
import android.os.Parcelable;

/** Guest side minimal ScanFilter / Builder（AOSP public surface）。 */
public final class ScanFilter implements Parcelable {
    public static final Parcelable.Creator<ScanFilter> CREATOR =
            new Parcelable.Creator<ScanFilter>() {
                @Override public ScanFilter createFromParcel(Parcel source) { return null; }
                @Override public ScanFilter[] newArray(int size) { return new ScanFilter[size]; }
            };

    private final String mDeviceName;
    private final String mDeviceAddress;
    private final ParcelUuid mServiceUuid;
    private final ParcelUuid mServiceUuidMask;
    private final ParcelUuid mServiceDataUuid;
    private final byte[] mServiceData;
    private final byte[] mServiceDataMask;
    private final int mManufacturerId;
    private final byte[] mManufacturerData;
    private final byte[] mManufacturerDataMask;

    private ScanFilter(Builder b) {
        mDeviceName = b.mDeviceName;
        mDeviceAddress = b.mDeviceAddress;
        mServiceUuid = b.mServiceUuid;
        mServiceUuidMask = b.mServiceUuidMask;
        mServiceDataUuid = b.mServiceDataUuid;
        mServiceData = b.mServiceData;
        mServiceDataMask = b.mServiceDataMask;
        mManufacturerId = b.mManufacturerId;
        mManufacturerData = b.mManufacturerData;
        mManufacturerDataMask = b.mManufacturerDataMask;
    }

    public static final class Builder {
        private String mDeviceName;
        private String mDeviceAddress;
        private ParcelUuid mServiceUuid;
        private ParcelUuid mServiceUuidMask;
        private ParcelUuid mServiceDataUuid;
        private byte[] mServiceData;
        private byte[] mServiceDataMask;
        private int mManufacturerId = -1;
        private byte[] mManufacturerData;
        private byte[] mManufacturerDataMask;

        public Builder() {}

        public Builder setDeviceName(String deviceName) {
            mDeviceName = deviceName;
            return this;
        }

        public Builder setDeviceAddress(String deviceAddress) {
            mDeviceAddress = deviceAddress;
            return this;
        }

        public Builder setServiceUuid(ParcelUuid serviceUuid) {
            mServiceUuid = serviceUuid;
            mServiceUuidMask = null;
            return this;
        }

        public Builder setServiceUuid(ParcelUuid serviceUuid, ParcelUuid uuidMask) {
            mServiceUuid = serviceUuid;
            mServiceUuidMask = uuidMask;
            return this;
        }

        public Builder setServiceData(ParcelUuid serviceDataUuid, byte[] serviceData) {
            mServiceDataUuid = serviceDataUuid;
            mServiceData = serviceData;
            mServiceDataMask = null;
            return this;
        }

        public Builder setServiceData(ParcelUuid serviceDataUuid, byte[] serviceData,
                                      byte[] serviceDataMask) {
            mServiceDataUuid = serviceDataUuid;
            mServiceData = serviceData;
            mServiceDataMask = serviceDataMask;
            return this;
        }

        public Builder setManufacturerData(int manufacturerId, byte[] manufacturerData) {
            mManufacturerId = manufacturerId;
            mManufacturerData = manufacturerData;
            mManufacturerDataMask = null;
            return this;
        }

        public Builder setManufacturerData(int manufacturerId, byte[] manufacturerData,
                                           byte[] manufacturerDataMask) {
            mManufacturerId = manufacturerId;
            mManufacturerData = manufacturerData;
            mManufacturerDataMask = manufacturerDataMask;
            return this;
        }

        public ScanFilter build() { return new ScanFilter(this); }
    }

    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel dest, int flags) {}

    public String getDeviceName() { return mDeviceName; }
    public ParcelUuid getServiceUuid() { return mServiceUuid; }
    public ParcelUuid getServiceUuidMask() { return mServiceUuidMask; }
    public ParcelUuid getServiceSolicitationUuid() { return null; }
    public ParcelUuid getServiceSolicitationUuidMask() { return null; }
    public String getDeviceAddress() { return mDeviceAddress; }
    public byte[] getServiceData() { return mServiceData; }
    public byte[] getServiceDataMask() { return mServiceDataMask; }
    public ParcelUuid getServiceDataUuid() { return mServiceDataUuid; }
    public int getManufacturerId() { return mManufacturerId; }
    public byte[] getManufacturerData() { return mManufacturerData; }
    public byte[] getManufacturerDataMask() { return mManufacturerDataMask; }
    public boolean matches(ScanResult scanResult) { return false; }
}