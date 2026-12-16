package android.bluetooth;

/** Minimal guest side BluetoothDevice carrier type. */
public class BluetoothDevice {
    public static final int BOND_NONE = 10;
    public static final int BOND_BONDING = 11;
    public static final int BOND_BONDED = 12;
    private final String mAddress;
    private final String mName;

    public BluetoothDevice(String address) {
        this(address, null);
    }

    public BluetoothDevice(String address, String name) {
        mAddress = address;
        mName = name;
    }

    public String getAddress() { return mAddress; }
    public String getName() { return mName; }
    public int getBondState() { return BOND_NONE; }
    public String getAlias() { return mName; }
    public int getType() { return 0; }
}
