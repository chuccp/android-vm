package android.bluetooth;

/** Minimal guest side BluetoothAdapter (disabled / absent state projection). */
public class BluetoothAdapter {
    public static final int STATE_OFF = 10;
    public static final int STATE_TURNING_ON = 11;
    public static final int STATE_ON = 12;
    public static final int STATE_TURNING_OFF = 13;
    public static final int ERROR = Integer.MIN_VALUE;

    BluetoothAdapter() {
    }

    public static BluetoothAdapter getDefaultAdapter() {
        return new BluetoothAdapter();
    }

    public boolean isEnabled() { return false; }
    public int getState() { return STATE_OFF; }
    public String getName() { return null; }
    public String getAddress() { return null; }
    public boolean isMultipleAdvertisementSupported() { return false; }
    public boolean isOffloadedFilteringSupported() { return false; }
    public boolean isOffloadedScanBatchingSupported() { return false; }
    public boolean isLe2MPhySupported() { return false; }
    public boolean isLeExtendedAdvertisingSupported() { return false; }
    public int getLeMaximumAdvertisingDataLength() { return 0; }
    public boolean startDiscovery() { return false; }
    public boolean cancelDiscovery() { return false; }
    public boolean isDiscovering() { return false; }
    public java.util.Set<BluetoothDevice> getBondedDevices() {
        return new java.util.HashSet<BluetoothDevice>();
    }
}
