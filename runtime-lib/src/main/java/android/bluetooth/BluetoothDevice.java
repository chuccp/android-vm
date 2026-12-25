package android.bluetooth;

/** Guest side BluetoothDevice（已配对/已连接蓝牙设备投影）。 */
public class BluetoothDevice {
    public static final int BOND_NONE = 10;
    public static final int BOND_BONDING = 11;
    public static final int BOND_BONDED = 12;

    public static final int DEVICE_TYPE_UNKNOWN = 0;
    public static final int DEVICE_TYPE_CLASSIC = 1;
    public static final int DEVICE_TYPE_LE = 2;
    public static final int DEVICE_TYPE_DUAL = 3;

    private final String mAddress;
    private final String mName;
    private final int mBondState;
    private final int mMajorClass;
    private final int mType;

    public BluetoothDevice(String address) {
        this(address, null);
    }

    public BluetoothDevice(String address, String name) {
        this(address, name, BOND_NONE, 0, DEVICE_TYPE_UNKNOWN);
    }

    BluetoothDevice(String address, String name, int bondState, int majorClass, int type) {
        mAddress = address;
        mName = name;
        mBondState = bondState;
        mMajorClass = majorClass;
        mType = type;
    }

    public String getAddress() { return mAddress; }
    public String getName() { return mName; }
    public int getBondState() { return mBondState; }
    public String getAlias() { return mName; }
    public int getType() { return mType; }

    boolean isAudioVideoDevice() {
        return (mMajorClass & 0x1F00) == 0x0400;
    }

    public BluetoothClass getBluetoothClass() {
        return new BluetoothClass(mMajorClass);
    }

    public boolean createBond() { return false; }
    public boolean removeBond() { return false; }

    @Override public String toString() { return mAddress; }

    @Override public boolean equals(Object other) {
        if (this == other) return true;
        if (!(other instanceof BluetoothDevice)) return false;
        String a = ((BluetoothDevice) other).mAddress;
        return mAddress == null ? a == null : mAddress.equals(a);
    }

    @Override public int hashCode() {
        return mAddress == null ? 0 : mAddress.hashCode();
    }
}
