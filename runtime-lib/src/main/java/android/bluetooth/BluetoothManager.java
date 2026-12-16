package android.bluetooth;

/** Minimal guest side BluetoothManager for Context.getSystemService("bluetooth"). */
public class BluetoothManager {
    private static final BluetoothAdapter ADAPTER = new BluetoothAdapter();

    public BluetoothManager() {
    }

    public BluetoothAdapter getAdapter() {
        return ADAPTER;
    }

    public int getConnectionState(BluetoothDevice device, int profile) {
        return BluetoothProfile.STATE_DISCONNECTED;
    }

    public java.util.List<BluetoothDevice> getConnectedDevices(int profile) {
        return new java.util.ArrayList<BluetoothDevice>();
    }
}
