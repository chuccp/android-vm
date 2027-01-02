package android.bluetooth;

/**
 * Guest side BluetoothAdapter：状态/名称/地址/已配对设备/Profile 连接态与
 * 音频设备表（audio.devices 中的蓝牙 A2DP/SCO 项）均投影自宿主快照，
 * 宿主系统蓝牙关闭或无适配器时与 AOSP 一致地返回 null / disabled。
 */
public class BluetoothAdapter {
    public static final int STATE_OFF = 10;
    public static final int STATE_TURNING_ON = 11;
    public static final int STATE_ON = 12;
    public static final int STATE_TURNING_OFF = 13;
    public static final int ERROR = Integer.MIN_VALUE;

    public static final String ACTION_STATE_CHANGED = "android.bluetooth.adapter.action.STATE_CHANGED";
    public static final String ACTION_CONNECTION_STATE_CHANGED =
            "android.bluetooth.adapter.action.CONNECTION_STATE_CHANGED";
    public static final int ERROR_CODE_SUCCESS = 0;

    BluetoothAdapter() {
    }

    static String snapshotString(String key) {
        try {
            return android.content.VmContext.hostSnapshotString(key);
        } catch (Throwable ignored) {
            return null;
        }
    }

    static int snapshotInt(String key, int fallback) {
        try {
            return android.content.VmContext.hostSnapshotInt(key, fallback);
        } catch (Throwable ignored) {
            return fallback;
        }
    }

    public static BluetoothAdapter getDefaultAdapter() {
        int available = snapshotInt("bluetooth.available", 1);
        if (available == 0) return null;
        return new BluetoothAdapter();
    }

    public BluetoothDevice getRemoteDevice(String address) {
        if (address == null) {
            throw new IllegalArgumentException("address is null");
        }
        if (!address.matches("(?i)^[0-9a-f]{2}(:[0-9a-f]{2}){5}$")) {
            throw new IllegalArgumentException("address " + address + " is not a valid Bluetooth address");
        }
        return new BluetoothDevice(address.toUpperCase(java.util.Locale.US));
    }

    public boolean isEnabled() {
        return snapshotInt("bluetooth.enabled", 0) != 0;
    }

    public int getState() {
        return isEnabled() ? STATE_ON : STATE_OFF;
    }

    public String getName() {
        String name = snapshotString("bluetooth.name");
        return name == null || name.isEmpty() ? null : name;
    }

    public String getAddress() {
        String address = snapshotString("bluetooth.address");
        return address == null || address.isEmpty() ? null : address;
    }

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
        java.util.Set<BluetoothDevice> out = new java.util.HashSet<BluetoothDevice>();
        String raw = snapshotString("bluetooth.devices");
        if (raw == null || raw.isEmpty()) return out;
        for (String item : raw.split(";")) {
            if (item.isEmpty()) continue;
            String[] parts = item.split("\\|", -1);
            if (parts.length < 2 || parts[1].isEmpty()) continue;
            String name = parts[0].isEmpty() ? null : parts[0];
            int major = 0;
            if (parts.length >= 3) {
                try { major = Integer.parseInt(parts[2]); } catch (Throwable ignored) {}
            }
            int type = (major & 0x1F00) == 0x0400
                    ? BluetoothDevice.DEVICE_TYPE_CLASSIC : BluetoothDevice.DEVICE_TYPE_UNKNOWN;
            out.add(new BluetoothDevice(parts[1], name, BluetoothDevice.BOND_BONDED, major, type));
        }
        return out;
    }

    /** 宿主 AudioManager 设备表中指定类型的输出蓝牙设备（SCO=7 / A2DP=8）。 */
    static java.util.List<BluetoothDevice> connectedAudioDevices(boolean a2dp) {
        java.util.ArrayList<BluetoothDevice> out = new java.util.ArrayList<BluetoothDevice>();
        String raw = snapshotString("audio.devices");
        if (raw != null && !raw.isEmpty()) {
            for (String item : raw.split(";")) {
                if (item.isEmpty()) continue;
                String[] parts = item.split("\\|", -1);
                if (parts.length < 6) continue;
                try {
                    int type = Integer.parseInt(parts[1]);
                    boolean sink = "1".equals(parts[3]);
                    boolean match = a2dp
                            ? type == android.media.AudioDeviceInfo.TYPE_BLUETOOTH_A2DP
                            : (type == android.media.AudioDeviceInfo.TYPE_BLUETOOTH_SCO
                                    || type == android.media.AudioDeviceInfo.TYPE_BLE_HEADSET);
                    if (!match || !sink || parts[5].isEmpty()) continue;
                    out.add(new BluetoothDevice(parts[5], parts[4].isEmpty() ? null : parts[4],
                            BluetoothDevice.BOND_BONDED, 0x0400, BluetoothDevice.DEVICE_TYPE_CLASSIC));
                } catch (Throwable ignored) {
                }
            }
        }
        if (out.isEmpty()) {
            int state = snapshotInt(a2dp ? "bluetooth.a2dpState" : "bluetooth.headsetState", 0);
            if (state == BluetoothProfile.STATE_CONNECTED) {
                // 快照可能不含音频设备表细节时，退回已配对音频设备
                BluetoothAdapter adapter = new BluetoothAdapter();
                for (BluetoothDevice d : adapter.getBondedDevices()) {
                    if (d.isAudioVideoDevice()) out.add(d);
                }
            }
        }
        return out;
    }

    public int getProfileConnectionState(int profile) {
        if (profile == BluetoothProfile.HEADSET) {
            return snapshotInt("bluetooth.headsetState", BluetoothProfile.STATE_DISCONNECTED);
        }
        if (profile == BluetoothProfile.A2DP) {
            return snapshotInt("bluetooth.a2dpState", BluetoothProfile.STATE_DISCONNECTED);
        }
        return BluetoothProfile.STATE_DISCONNECTED;
    }

    public boolean getProfileProxy(android.content.Context context,
                                   BluetoothProfile.ServiceListener listener, int profile) {
        final BluetoothProfile proxy;
        if (profile == BluetoothProfile.HEADSET) {
            proxy = new BluetoothHeadset();
        } else if (profile == BluetoothProfile.A2DP) {
            proxy = new BluetoothA2dp();
        } else {
            return false;
        }
        if (listener == null) return false;
        try {
            new android.os.Handler(android.os.Looper.getMainLooper()).post(new Runnable() {
                @Override public void run() {
                    listener.onServiceConnected(profile, proxy);
                }
            });
        } catch (Throwable ignored) {
            listener.onServiceConnected(profile, proxy);
        }
        return true;
    }

    public void closeProfileProxy(int profile, BluetoothProfile proxy) {
    }

    public android.bluetooth.le.BluetoothLeScanner getBluetoothLeScanner() {
        return isEnabled() ? new android.bluetooth.le.BluetoothLeScanner() : null;
    }

    public android.bluetooth.le.BluetoothLeAdvertiser getBluetoothLeAdvertiser() {
        return isEnabled() ? new android.bluetooth.le.BluetoothLeAdvertiser() : null;
    }

    public interface LeScanCallback {
        void onLeScan(BluetoothDevice device, int rssi, byte[] scanRecord);
    }

    public boolean startLeScan(LeScanCallback callback) {
        return false;
    }

    public boolean startLeScan(java.util.UUID[] serviceUuids, LeScanCallback callback) {
        return false;
    }

    public void stopLeScan(LeScanCallback callback) {
    }
}
