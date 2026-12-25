package android.bluetooth;

/** Guest side BluetoothManager for Context.getSystemService("bluetooth")。 */
public class BluetoothManager {
    public BluetoothManager() {
    }

    public BluetoothAdapter getAdapter() {
        return BluetoothAdapter.getDefaultAdapter();
    }

    public int getConnectionState(BluetoothDevice device, int profile) {
        BluetoothAdapter adapter = getAdapter();
        if (adapter == null || !adapter.isEnabled()) return BluetoothProfile.STATE_DISCONNECTED;
        if (profile == BluetoothProfile.HEADSET) {
            return new BluetoothHeadset().getConnectionState(device);
        }
        if (profile == BluetoothProfile.A2DP) {
            return new BluetoothA2dp().getConnectionState(device);
        }
        return BluetoothProfile.STATE_DISCONNECTED;
    }

    public java.util.List<BluetoothDevice> getConnectedDevices(int profile) {
        BluetoothAdapter adapter = getAdapter();
        if (adapter == null || !adapter.isEnabled()) {
            return new java.util.ArrayList<BluetoothDevice>();
        }
        if (profile == BluetoothProfile.HEADSET) {
            return new BluetoothHeadset().getConnectedDevices();
        }
        if (profile == BluetoothProfile.A2DP) {
            return new BluetoothA2dp().getConnectedDevices();
        }
        return new java.util.ArrayList<BluetoothDevice>();
    }
}
