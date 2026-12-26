package android.bluetooth.le;

/** Guest side minimal BluetoothLeAdvertiser（宿主未实现 BLE 广播时 no-op）。 */
public final class BluetoothLeAdvertiser {
    public BluetoothLeAdvertiser() {}

    public void startAdvertising(AdvertiseSettings settings, AdvertiseData advertiseData,
                                 AdvertiseCallback callback) {
    }

    public void startAdvertising(AdvertiseSettings settings, AdvertiseData advertiseData,
                                 AdvertiseData scanResponse, AdvertiseCallback callback) {
    }

    public void stopAdvertising(AdvertiseCallback callback) {
    }
}