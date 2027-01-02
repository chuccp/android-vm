package android.companion;

import android.bluetooth.BluetoothDevice;

/** android.companion.BluetoothDeviceFilter（AOSP 公开面补齐）。 */
public final class BluetoothDeviceFilter extends DeviceFilter<BluetoothDevice> {
    private BluetoothDeviceFilter() {
    }

    @Override
    protected boolean matches(BluetoothDevice device) {
        return false;
    }

    @Override
    protected String getDeviceTypeString() {
        return "Bluetooth";
    }

    @Override
    public int describeContents() {
        return 0;
    }

    @Override
    public void writeToParcel(android.os.Parcel dest, int flags) {
    }

    public static final class Builder {
        public Builder() {
        }

        public Builder setNamePattern(java.util.regex.Pattern namePattern) {
            return this;
        }

        public Builder addServiceUuid(android.os.ParcelUuid serviceUuid) {
            return this;
        }

        public BluetoothDeviceFilter build() {
            return new BluetoothDeviceFilter();
        }
    }
}
